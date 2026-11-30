#pragma execution_character_set("utf-8")

#include "IRibbonHost.h"
#include "mPanelHostProvider.h"
#include "mWorkbenchExtensionProvider.h"

#include "MotionExeSelfTest.h"
#include "MotionExtendedPanels.h"
#include "MotionFeatureVisibilityConfig.h"
#include "MotionJsonBridge.h"
#include "MotionModeInspectorDialog.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionSolverController.h"
#include "MotionTreeIcons.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionCouplingBase.h"
#include "mMotionCouplingGear.h"
#include "mMotionCouplingGearRack.h"
#include "mMotionDistanceSensor.h"
#include "mMotionDriveBase.h"
#include "mMotionForceElement.h"
#include "mMotionJointBasic.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionRefMap.h"
#include "mMotionSpringPanel.h"
#include "mMotionVectorSymbolHelper.h"

#include "ThemeManager.h"
#include "mAppConfiguration.h"
#include "mFramelessMessageBox.h"
#include "mGlobalSignals.h"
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
#include <QDialog>
#include <QIcon>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QMessageBox>
#include <QObject>
#include <QPixmap>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <initializer_list>

static void initMotionQrcResources()
{
    // Q_INIT_RESOURCE 必须在全局命名空间调用
    Q_INIT_RESOURCE(MotionResources);
}

namespace MxMotionExt
{
    namespace
    {
        // 本地扩展树节点类型（>= 20000，零侵入公共库 MxFunctions::BrowserTreeType）
        enum LocalMotionTreeType : int
        {
            ExtTree_BodyDriveParent    = 20001,
            ExtTree_BodyDriveChild     = 20002,
            ExtTree_MnfFlexChild       = 20003,
            ExtTree_SoftStopChild      = 20004,
            ExtTree_TensionCableChild  = 20005,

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
            ExtTree_NativeExportChild  = 20028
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
                    {"Revolute", "Motion/joint_revolute.png"},
                    {"Translational", "Motion/joint_prismatic.png"},
                    {"Cylindrical", "Motion/joint_cylindrical.png"},
                    {"Spherical", "Motion/joint_spherical.png"},
                    {"Fixed", "Motion/joint_fixed.png"},
                    {"Universal", "Motion/joint_universal.png"},
                    {"PointPlane", "Motion/joint_pointPlane.png"},
                    {"Line", "Motion/joint_line.png"},
                    {"Parallel", "Motion/joint_parallel.png"},
                    {"Perpendicular", "Motion/joint_perpendicular.png"},
                    {"Direction", "Motion/joint_direction.png"},
                    {"Centripetal", "Motion/joint_centripetal.png"},
                    {"ConstantVelocity", "Motion/joint_cv.png"},
                    {"Hooke", "Motion/joint_hooke.png"},
                    {"Screw", "Motion/joint_screw.png"},
                    {"Planar", "Motion/joint_planar.png"},
                    {"Coupling", "Motion/joint_coupling.png"},
                    {"Gear", "Motion/joint_gear.png"},
                    {"PointLine", "Motion/joint_pointLine.png"},
                    {"PointOnCurve", "Motion/joint_pointOnCurve.png"},
                    {"PointOnSurface", "Motion/joint_pointOnSurface.png"},
                    {"CurveOnCurve", "Motion/joint_curveOnCurve.png"}
                };
                return iconResPath(jp.value(row.value("jointType").toString(), "BrowserTree/motion_connectorParentItem.png"));
            }
            if (collection == QLatin1String("couplings"))
            {
                const QString ct = row.value("couplingType").toString();
                if (ct == QLatin1String("Gear")) return iconResPath("Motion/coupling_gear.png");
                if (ct == QLatin1String("GearRack")) return iconResPath("Motion/coupling_gearRack.png");
                if (ct == QLatin1String("Cable")) return iconResPath("Motion/coupling_cable.png");
                return iconResPath("Motion/coupling_cam.svg");
            }
            if (collection == QLatin1String("drives") || collection == QLatin1String("bodyDrives"))
                return iconResPath("Motion/drive.png");
            if (collection == QLatin1String("springs"))
            {
                const QString st = row.value("springType").toString();
                if (st == QLatin1String("Translational")) return iconResPath("Motion/tcSpring.png");
                if (st == QLatin1String("Torsional")) return iconResPath("Motion/torsionSpring.png");
                return iconResPath("Motion/force_spring.png");
            }
            if (collection == QLatin1String("softStops")) return iconResPath("Motion/force_uni.png");
            if (collection == QLatin1String("tensionCables")) return iconResPath("Motion/coupling_cable.png");
            if (collection == QLatin1String("vectorForces"))
            {
                static const QMap<QString, const char*> fp{
                    {"Force", "Motion/force_vector.png"}, {"Torque", "Motion/force_torque.png"},
                    {"TriForce", "Motion/force_tri.png"}, {"TriTorque", "Motion/force_tri_torque.png"},
                    {"Bushing", "Motion/bush.png"}, {"ScalarForce", "Motion/force.png"}, {"ScalarTorque", "Motion/moment.png"}
                };
                return iconResPath(fp.value(row.value("loadType").toString(), "Motion/force_vector.png"));
            }
            if (collection == QLatin1String("scalarForces")) return iconResPath("Motion/force.png");
            if (collection == QLatin1String("scalarTorques")) return iconResPath("Motion/moment.png");
            if (collection == QLatin1String("threePointForces")) return iconResPath("Motion/force_tri.png");
            if (collection == QLatin1String("threePointTorques")) return iconResPath("Motion/force_tri_torque.png");
            if (collection == QLatin1String("contacts")) return iconResPath("Motion/contact.png");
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
            if (collection == QLatin1String("scenarios")) return iconResPath("BrowserTree/motion_solveParentItem.png");
            return iconResPath("BrowserTree/motion.png");
        }

        MechPreData::mTreeItem* makeItem(int modelID, int rawTreeType, const QString& text, int phyID, const QString& iconPath)
        {
            return new MechPreData::mTreeItem(
                modelID,
                static_cast<MxFunctions::BrowserTreeType>(rawTreeType),
                text,
                phyID,
                MxFunctions::Tree_Yes,
                iconPath);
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
            default: return {};
            }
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
                // 12 个常驻核心多体分组（与原多体工作台单根树一级分组一致）
                {MxFunctions::Motion_MovingBodyParentItem,   MxFunctions::Motion_MovingBodyChildItem,   "运动体",   "BrowserTree/motion_movingBodyParentItem.png", {"bodies"}, true},
                {MxFunctions::Motion_AutoFlexParentItem,     MxFunctions::Motion_AutoFlexChildItem,     "柔性体",   "Motion/mnf.png",                              {"autoFlexBodies", "importedMnfBodies"}, true},
                {MxFunctions::Motion_ConnectorParentItem,    MxFunctions::Motion_ConnectorChildItem,    "运动副",   "BrowserTree/motion_connectorParentItem.png",  {"joints"}, true},
                {MxFunctions::Motion_CouplingParentItem,     MxFunctions::Motion_CouplingChildItem,     "耦合副",   "BrowserTree/motion_couplingParentItem.png",   {"couplings"}, true},
                {MxFunctions::Motion_DriveParentItem,        MxFunctions::Motion_DriveChildItem,        "驱动",     "BrowserTree/motion_driveParentItem.png",      {"drives", "bodyDrives"}, true},
                {MxFunctions::Motion_SpringParentItem,       MxFunctions::Motion_SpringChildItem,       "弹簧",     "Motion/force_spring.png",                     {"springs"}, true},
                {MxFunctions::Motion_LiYuanParentItem,       MxFunctions::Motion_LiYuanChildItem,       "力元",     "BrowserTree/motion_liYuanParentItem.png",     {"vectorForces", "scalarForces", "scalarTorques", "threePointForces", "threePointTorques", "softStops", "tensionCables"}, true},
                {MxFunctions::Motion_SensorParentItem,       MxFunctions::Motion_SensorChildItem,       "传感器",   "Motion/sensor.png",                           {"sensors"}, true},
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
                {ExtTree_EmaParent,         ExtTree_EmaChild,         "机电作动器 EMA", "Motion/mp_ema_actuator.svg",   {"emaActuators"},        false}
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
                                break;
                            }
                        }
                        if (parentType != 0 && childType != 0)
                            syncSingleEntityTreeItem(parentType, childType, {col}, id, isCreate);
                        else
                            queueSubtreeRefresh();
                    });
            connect(bus, &MotionWorkbenchSignals::solveFinishedSig, this,
                    [this](int scenarioId, bool) { ensureScenarioResultLeavesInTree(scenarioId); });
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

            mItemKey modelRootKey;
            modelRootKey._modelID = modelID;
            modelRootKey._treeType = MxFunctions::ModelRootItem;
            modelRootKey._phyID = 0;
            MechPreData::mTreeItem* modelRoot = m_lastTreeModel->treeItemFromKey(modelRootKey);
            if (!modelRoot)
                return;

            buildMotionSubtree(m_lastTreeView, m_lastTreeModel, modelData, modelID, modelRoot);
            enforceSingleRootMotionTree(m_lastTreeView, m_lastTreeModel, modelID);
        }

        bool handleRename(MechPreData::mTreeModel* /*treeModel*/,
                          MechPreData::mTreeItem* /*item*/,
                          int modelID,
                          int treeType,
                          int phyID,
                          const QString& /*oldName*/,
                          QString& inOutNewName) override
        {
            const QString trimmed = inOutNewName.trimmed();
            if (trimmed.isEmpty() || phyID < 0)
                return false;
            ModelData::mModelData* md = lookupModelById(modelID);
            if (!md)
                return false;

            auto& rec = MotionModelStore::instance().ensure(modelID);
            const auto phyType = physicalTypeForTreeType(treeType);
            if (phyType != MxFunctions::Physical_Error)
            {
                if (rec.isExistMotionName(phyType, trimmed) && rec.getMotionIDByName(phyType, trimmed) != phyID)
                {
                    MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                        1, QStringLiteral("名称“%1”已存在，请使用其他名称！").arg(trimmed), true);
                    return false;
                }
            }
            else
            {
                const QString col = collectionForChildTreeType(treeType);
                if (!col.isEmpty())
                {
                    syncRecordToDocument(md, rec);
                    for (const auto& v : rec.extDoc.collection(col))
                    {
                        const QJsonObject r = v.toObject();
                        if (r.value("id").toInt(-1) != phyID && r.value("name").toString().trimmed() == trimmed)
                        {
                            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                                1, QStringLiteral("名称“%1”已存在，请使用其他名称！").arg(trimmed), true);
                            return false;
                        }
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
                if (auto* d = rec.joints.getData(phyID)) { d->setName(trimmed); renamed = true; }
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
            case MxFunctions::Motion_ControlInputChildItem:
                if (auto* d = rec.controlInputs.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            case MxFunctions::Motion_ScenarioChildItem:
                if (auto* d = rec.scenarios.getData(phyID)) { d->setName(trimmed); renamed = true; }
                break;
            default:
            {
                const QString col = collectionForChildTreeType(treeType);
                if (!col.isEmpty())
                {
                    syncRecordToDocument(md, rec);
                    QJsonObject row = rec.extDoc.entity(col, phyID);
                    if (!row.isEmpty())
                    {
                        row.insert("name", trimmed);
                        upsertExtendedEntity(md, rec, col, row);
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
                // 驱动父节点：为其目标运动副补建符号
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
                            MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(
                                symbolController, rec.joints.getData(tj), rendWidget);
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
            case ExtTree_TensionCableChild:
                outRibbonTabName = QStringLiteral("连接与力元");
                hub->openEditExtendedEntity(QStringLiteral("tensionCables"), phyID);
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
                outRibbonTabName = QStringLiteral("机电液");
                return true;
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
                outRibbonTabName = QStringLiteral("机电液");
                const QString col = collectionForChildTreeType(treeType);
                hub->openEditExtendedEntity(col, phyID);
                return true;
            }
            case MxFunctions::Motion_ScenarioParentItem:
                outRibbonTabName = QStringLiteral("求解");
                return true;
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
                               int /*modelID*/,
                               int treeType,
                               int phyID) override
        {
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

            auto* hub = MotionPanelHub::instance();
            const int phyID = phyIDs.empty() ? -1 : phyIDs.front();

            const auto addAct = [&](const char* iconPath, const QString& text, std::function<void()> fn) {
                QAction* a = menu->addAction(*iconPath ? iconRes(iconPath) : QIcon(), text);
                QObject::connect(a, &QAction::triggered, menu, std::move(fn));
                return a;
            };

            if (treeType == MxFunctions::Motion_RootItem)
            {
                addAct("Motion/movingBody.png", QStringLiteral("新建运动体…"), [hub] { hub->openNewBody(); });
                addAct("xuanzequanbu.png", QStringLiteral("一键生成全部运动体"), [hub] { hub->createBodiesOneKey(false); });
                addAct("Motion/mnf.png", QStringLiteral("新建自动柔性体…"), [hub] { hub->openNewAutoFlex(); });
                addAct("Motion/mnf.png", QStringLiteral("导入外部 MNF 柔性体…"), [hub] { hub->importMnf(); });
                menu->addSeparator();
                addAct("Motion/joint_revolute.png", QStringLiteral("新建旋转副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); });
                addAct("Motion/joint_prismatic.png", QStringLiteral("新建移动副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); });
                addAct("Motion/coupling_gear.png", QStringLiteral("新建齿轮副…"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
                addAct("Motion/drive.png", QStringLiteral("新建关节驱动…"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
                addAct("Motion/drive.png", QStringLiteral("新建运动体驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
                addAct("Motion/force_spring.png", QStringLiteral("新建体点弹簧…"), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
                addAct("Motion/force_vector.png", QStringLiteral("新建矢量力…"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
                addAct("Motion/contact.png", QStringLiteral("新建接触力…"), [hub] { hub->openNewContact(); });
                menu->addSeparator();
                auto* mpSub = menu->addMenu(iconRes("Motion/mp_schematic.svg"), QStringLiteral("新建机电液元件"));
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_cylinder.svg"), QStringLiteral("液压缸")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_motor.svg"), QStringLiteral("液压马达")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicMotors")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_pump.svg"), QStringLiteral("液压泵")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_valve_directional.svg"), QStringLiteral("换向阀")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_valve_relief.svg"), QStringLiteral("溢流阀")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_chamber.svg"), QStringLiteral("液压容腔节点")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_elec_motor.svg"), QStringLiteral("伺服电机")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("electricMotors")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_power_supply.svg"), QStringLiteral("直流电源")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("powerSupplies")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_inverter.svg"), QStringLiteral("伺服逆变器")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("inverters")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_eha_actuator.svg"), QStringLiteral("电液作动器 EHA")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("ehaActuators")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_ema_actuator.svg"), QStringLiteral("机电作动器 EMA")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("emaActuators")); });
                MechMainWindow::ThemeManager::applyMenuStyle(mpSub);

                addAct("Motion/mp_schematic.svg", QStringLiteral("打开机电液二维原理图…"), [hub] { hub->showMultiphysicsSchematic(false); });
                addAct("BrowserTree/motion_solveParentItem.png", QStringLiteral("新建求解方案…"), [hub] { hub->openNewScenario(); });
                menu->addSeparator();
                addAct("homepage/daoru3x.png", QStringLiteral("导入运动数据 (*.motion.json)…"), [hub] { hub->importMotionJsonInteractive(); });
                addAct("homepage/daochu3x.png", QStringLiteral("导出运动数据 (*.motion.json)…"), [hub] { hub->exportMotionJsonInteractive(); });
                menu->addSeparator();
                addAct("BrowserTree/shanchu.png", QStringLiteral("清空全部运动数据"), [this, treeView, modelID] {
                    const auto ans = MechMainWindow::mFramelessMessageBox::warning(
                        treeView, QStringLiteral("警告"),
                        QStringLiteral("将清空当前模型下的全部多体与机电液数据（几何与网格保留）。是否继续？"),
                        QMessageBox::Ok | QMessageBox::Cancel,
                        QMessageBox::Cancel);
                    if (ans == QMessageBox::Ok)
                    {
                        if (auto* host = MechCommon::panelHostRef())
                            host->unEditInfoWindow();
                        MotionModelStore::instance().clearModel(modelID);
                        queueSubtreeRefresh();
                    }
                });
                return true;
            }

            // 分组父节点右键菜单
            switch (treeType)
            {
            case MxFunctions::Motion_MovingBodyParentItem:
                addAct("Motion/movingBody.png", QStringLiteral("新建运动体…"), [hub] { hub->openNewBody(); });
                addAct("Motion/bodyBatch.png", QStringLiteral("批量定义运动体…"), [hub] { hub->openBodyBatch(); });
                addAct("xuanzequanbu.png", QStringLiteral("一键生成全部运动体"), [hub] { hub->createBodiesOneKey(false); });
                return true;
            case MxFunctions::Motion_AutoFlexParentItem:
                addAct("Motion/mnf.png", QStringLiteral("新建自动柔性体…"), [hub] { hub->openNewAutoFlex(); });
                addAct("Motion/mnf.png", QStringLiteral("导入外部 MNF 柔性体…"), [hub] { hub->importMnf(); });
                return true;
            case MxFunctions::Motion_ConnectorParentItem:
                addAct("Motion/joint_revolute.png", QStringLiteral("新建旋转副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); });
                addAct("Motion/joint_prismatic.png", QStringLiteral("新建移动副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); });
                addAct("Motion/joint_cylindrical.png", QStringLiteral("新建柱面副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Cylindrical); });
                addAct("Motion/joint_spherical.png", QStringLiteral("新建球面副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Spherical); });
                addAct("Motion/joint_fixed.png", QStringLiteral("新建固定副…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Fixed); });
                addAct("Motion/joint_universal.png", QStringLiteral("新建万向节…"), [hub] { hub->openNewJoint(MxFunctions::JointType::Universal); });
                return true;
            case MxFunctions::Motion_CouplingParentItem:
                addAct("Motion/coupling_gear.png", QStringLiteral("新建齿轮副…"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
                addAct("Motion/coupling_gearRack.png", QStringLiteral("新建齿轮齿条副…"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::GearRack); });
                addAct("Motion/coupling_cable.png", QStringLiteral("新建线缆副…"), [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Cable); });
                return true;
            case MxFunctions::Motion_DriveParentItem:
                addAct("Motion/drive.png", QStringLiteral("新建关节位置驱动…"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position); });
                addAct("Motion/drive.png", QStringLiteral("新建关节速度驱动…"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
                addAct("Motion/drive.png", QStringLiteral("新建关节力/力矩驱动…"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force); });
                menu->addSeparator();
                addAct("Motion/drive.png", QStringLiteral("新建运动体平移位移驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
                addAct("Motion/drive.png", QStringLiteral("新建运动体转角驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); });
                addAct("Motion/drive.png", QStringLiteral("新建运动体六自由度位姿驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
                return true;
            case ExtTree_BodyDriveParent:
                addAct("Motion/drive.png", QStringLiteral("新建平移位移驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); });
                addAct("Motion/drive.png", QStringLiteral("新建转角驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); });
                addAct("Motion/drive.png", QStringLiteral("新建六自由度位姿驱动…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); });
                return true;
            case MxFunctions::Motion_SpringParentItem:
                addAct("Motion/force_spring.png", QStringLiteral("新建体点弹簧…"), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
                addAct("Motion/tcSpring.png", QStringLiteral("新建拉压弹簧…"), [hub] { hub->openNewSpring(MechMotionData::SpringType::Translational); });
                addAct("Motion/torsionSpring.png", QStringLiteral("新建扭转弹簧…"), [hub] { hub->openNewSpring(MechMotionData::SpringType::Torsional); });
                return true;
            case MxFunctions::Motion_LiYuanParentItem:
                addAct("Motion/force_vector.png", QStringLiteral("新建矢量力…"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
                addAct("Motion/force_torque.png", QStringLiteral("新建矢量力矩…"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Torque); });
                addAct("Motion/bush.png", QStringLiteral("新建衬套力…"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Bushing); });
                addAct("Motion/force_uni.png", QStringLiteral("新建单边止挡…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("softStops")); });
                addAct("Motion/coupling_cable.png", QStringLiteral("新建只拉绳索…"), [hub] { hub->openNewExtendedEntity(QStringLiteral("tensionCables")); });
                return true;
            case MxFunctions::Motion_ContactParentItem:
                addAct("Motion/contact.png", QStringLiteral("新建接触力…"), [hub] { hub->openNewContact(); });
                return true;
            case MxFunctions::Motion_MarkerParentItem:
                addAct("caotu/dian.png", QStringLiteral("新建标记点…"), [hub] { hub->openNewMarker(); });
                return true;
            case MxFunctions::Motion_SensorParentItem:
                addAct("Motion/sensor_displacement.png", QStringLiteral("新建体位移传感器…"), [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); });
                addAct("Motion/sensor_jointReaction.png", QStringLiteral("新建关节反力传感器…"), [hub] { hub->openNewSensor(MechMotionData::SensorType::JointReaction); });
                addAct("Motion/sensor_distance.png", QStringLiteral("新建距离传感器…"), [hub] { hub->openNewSensor(MechMotionData::SensorType::Distance); });
                return true;
            case MxFunctions::Motion_ControllerParentItem:
                addAct("Motion/controlCalculation.png", QStringLiteral("新建 PID 控制器…"), [hub] { hub->openNewController(); });
                return true;
            case MxFunctions::Motion_ControlInputParentItem:
                addAct("Motion/controlInput.png", QStringLiteral("新建控制输入…"), [hub] { hub->openNewControlInput(); });
                return true;
            case MxFunctions::Motion_ScenarioParentItem:
                addAct("BrowserTree/motion_solveParentItem.png", QStringLiteral("新建求解方案…"), [hub] { hub->openNewScenario(); });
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
                addAct("Motion/mp_schematic.svg", QStringLiteral("打开回路原理图…"), [hub] { hub->showMultiphysicsSchematic(false); });
                addAct("Motion/mp_circuit_check.svg", QStringLiteral("机电液回路检查…"), [treeView] { MotionSolverController::instance()->showDiagnosticsDialog(treeView, -1, QStringLiteral("液压回路")); });
                addAct("Motion/mp_hyd_fluid.svg", QStringLiteral("全局油液设置…"), [hub] { hub->openHydraulicFluidPanel(); });
                return true;
            default:
                break;
            }

            // 结果子节点快捷操作
            if (treeType == MxFunctions::Motion_AnimationChildItem || treeType == MxFunctions::Motion_CurveChildItem
                || treeType == MxFunctions::Motion_LoadExportChildItem || treeType == ExtTree_NativeExportChild)
            {
                QString dummyTab;
                addAct("", QStringLiteral("打开面板"), [this, treeType, phyID, dummyTab]() mutable {
                    handleSingleClick(nullptr, nullptr, 0, treeType, phyID, dummyTab);
                });
                return true;
            }

            // 具体实体子节点右键菜单（编辑、重命名、复制、删除、专属动作）
            const QString col = collectionForChildTreeType(treeType);
            if (!col.isEmpty() && phyID >= 0)
            {
                if (treeType == MxFunctions::Motion_ScenarioChildItem)
                {
                    addAct("Motion/drive.png", QStringLiteral("立即求解"), [treeView, phyID] {
                        MotionSolverController::instance()->startSolve(phyID, treeView);
                    });
                    addAct("Motion/joint_fixed.png", QStringLiteral("约束与自由度诊断…"), [treeView, phyID] {
                        MotionSolverController::instance()->showDiagnosticsDialog(treeView, phyID, QStringLiteral("约束与自由度"));
                    });
                    menu->addSeparator();
                }
                if (treeType == MxFunctions::Motion_AutoFlexChildItem)
                {
                    if (auto* md = lookupModelById(modelID)) {
                        auto& rec = MotionModelStore::instance().ensure(modelID);
                        if (auto* af = rec.autoFlexes.getData(phyID)) {
                            const bool curEn = af->isEnabled();
                            addAct("Motion/mnf.png", curEn ? QStringLiteral("停用当前自动柔性体") : QStringLiteral("启用为当前柔性体（自动停用同刚体MNF）"),
                                   [this, md, modelID, phyID, curEn, hub] {
                                auto& r = MotionModelStore::instance().ensure(modelID);
                                if (auto* targetAf = r.autoFlexes.getData(phyID)) {
                                    targetAf->setEnabled(!curEn);
                                    const int bId = MechMainWindow::mMotionRefMap::get(
                                        MxFunctions::Physical_MotionAutoFlex, phyID, MxFunctions::Physical_MotionBody);
                                    if (!curEn && bId >= 0)
                                        enforceBodyFlexMutualExclusion(md, r, bId, /*useImportedMnf=*/false, phyID);
                                    syncRecordToDocument(md, r);
                                    emit MotionWorkbenchSignals::instance()->createUpdateMotionAutoFlexSig(false, phyID);
                                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                                    hub->openEditAutoFlex(phyID);
                                }
                            });
                        }
                    }
                    addAct("Motion/mnf.png", QStringLiteral("检查真实模态振型…"), [treeView, phyID] {
                        inspectAutoFlexModesInteractive(treeView, phyID);
                    });
                }
                if (treeType == ExtTree_MnfFlexChild)
                {
                    if (auto* md = lookupModelById(modelID)) {
                        auto& rec = MotionModelStore::instance().ensure(modelID);
                        syncRecordToDocument(md, rec);
                        const auto row = rec.extDoc.entity(QStringLiteral("importedMnfBodies"), phyID);
                        if (!row.isEmpty()) {
                            const bool curEn = row.value("enabled").toBool(true);
                            addAct("Motion/mnf.png", curEn ? QStringLiteral("停用当前 MNF 柔性体") : QStringLiteral("启用为当前柔性体（自动停用同刚体自动柔性体）"),
                                   [this, md, modelID, phyID, curEn, hub] {
                                auto& r = MotionModelStore::instance().ensure(modelID);
                                syncRecordToDocument(md, r);
                                auto next = r.extDoc.entity(QStringLiteral("importedMnfBodies"), phyID);
                                if (!next.isEmpty()) {
                                    next["enabled"] = !curEn;
                                    upsertExtendedEntity(md, r, QStringLiteral("importedMnfBodies"), next);
                                    const int bId = next.value("targetBodyId").toInt(-1);
                                    if (!curEn && bId >= 0)
                                        enforceBodyFlexMutualExclusion(md, r, bId, /*useImportedMnf=*/true, phyID);
                                    emit MotionWorkbenchSignals::instance()->createUpdateExtendedEntitySig(QStringLiteral("importedMnfBodies"), phyID, false);
                                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                                    hub->openEditExtendedEntity(QStringLiteral("importedMnfBodies"), phyID);
                                }
                            });
                        }
                    }
                    addAct("Motion/mnf.png", QStringLiteral("查看振型 / 调整接口…"), [hub, phyID] {
                        hub->importMnf(QString(), phyID);
                    });
                }
                if (isMultiphysicsCircuitCollection(col))
                {
                    addAct("Motion/mp_schematic.svg", QStringLiteral("在回路原理图中定位"), [hub, col, phyID] {
                        hub->showMultiphysicsSchematic(false);
                        hub->syncSchematicSelection(col, phyID, true);
                    });
                }

                if (treeView)
                {
                    addAct("BrowserTree/chongminmin.png", QStringLiteral("重命名"), [treeView] {
                        if (treeView->currentIndex().isValid())
                            treeView->edit(treeView->currentIndex());
                    });
                }

                addAct("BrowserTree/fuzhi.png", QStringLiteral("复制"), [this, modelID, treeType, col, phyID] {
                    copyTreeEntity(modelID, treeType, col, phyID);
                });

                addAct("BrowserTree/shanchu.png", QStringLiteral("删除"), [this, modelID, treeType, col, phyIDs] {
                    deleteTreeEntities(modelID, treeType, col, phyIDs);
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
            if (treeType == MxFunctions::ModelRootItem)
            {
                // 替换底座结构隐式“创建(工况/属性/坐标系/集合/接触)”子菜单为多体创建入口，保留重命名/复制模型/清空/删除模型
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

                const auto insertAct = [&](const char* iconPath, const QString& text, std::function<void()> fn) {
                    auto* a = new QAction(*iconPath ? iconRes(iconPath) : QIcon(), text, menu);
                    QObject::connect(a, &QAction::triggered, menu, std::move(fn));
                    menu->insertAction(firstKeptAction, a);
                    return a;
                };

                insertAct("Motion/movingBody.png", QStringLiteral("新建运动体…"), [hub] { hub->openNewBody(); });
                insertAct("xuanzequanbu.png", QStringLiteral("一键生成全部运动体"), [hub] { hub->createBodiesOneKey(false); });
                insertAct("Motion/mnf.png", QStringLiteral("新建自动柔性体…"), [hub] { hub->openNewAutoFlex(); });
                insertAct("Motion/mnf.png", QStringLiteral("导入外部 MNF 柔性体…"), [hub] { hub->importMnf(); });

                auto* jntSub = new MechMainWindow::mUiMenu(QStringLiteral("新建运动副"), menu);
                jntSub->setIcon(iconRes("BrowserTree/motion_connectorParentItem.png"));
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_revolute.png"), QStringLiteral("旋转副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_prismatic.png"), QStringLiteral("移动副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_cylindrical.png"), QStringLiteral("柱面副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Cylindrical); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_spherical.png"), QStringLiteral("球面副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Spherical); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_fixed.png"), QStringLiteral("固定副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Fixed); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_universal.png"), QStringLiteral("万向节")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Universal); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_screw.png"), QStringLiteral("螺纹副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Screw); });
                QObject::connect(jntSub->addAction(iconRes("Motion/joint_planar.png"), QStringLiteral("平面副")), &QAction::triggered, menu, [hub] { hub->openNewJoint(MxFunctions::JointType::Planar); });
                MechMainWindow::ThemeManager::applyMenuStyle(jntSub);
                menu->insertMenu(firstKeptAction, jntSub);

                auto* cplSub = new MechMainWindow::mUiMenu(QStringLiteral("新建耦合副"), menu);
                cplSub->setIcon(iconRes("BrowserTree/motion_couplingParentItem.png"));
                QObject::connect(cplSub->addAction(iconRes("Motion/coupling_gear.png"), QStringLiteral("齿轮副")), &QAction::triggered, menu, [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); });
                QObject::connect(cplSub->addAction(iconRes("Motion/coupling_gearRack.png"), QStringLiteral("齿轮齿条副")), &QAction::triggered, menu, [hub] { hub->openNewCoupling(MxFunctions::CouplingType::GearRack); });
                QObject::connect(cplSub->addAction(iconRes("Motion/coupling_cable.png"), QStringLiteral("线缆副")), &QAction::triggered, menu, [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Cable); });
                MechMainWindow::ThemeManager::applyMenuStyle(cplSub);
                menu->insertMenu(firstKeptAction, cplSub);

                insertAct("Motion/drive.png", QStringLiteral("新建驱动…"), [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); });
                insertAct("Motion/force_spring.png", QStringLiteral("新建体点弹簧…"), [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); });
                insertAct("Motion/force_vector.png", QStringLiteral("新建矢量力…"), [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); });
                insertAct("Motion/contact.png", QStringLiteral("新建接触力…"), [hub] { hub->openNewContact(); });

                auto* mpSub = new MechMainWindow::mUiMenu(QStringLiteral("新建机电液元件"), menu);
                mpSub->setIcon(iconRes("Motion/mp_schematic.svg"));
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_cylinder.svg"), QStringLiteral("液压缸")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicCylinders")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_motor.svg"), QStringLiteral("液压马达")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicMotors")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_pump.svg"), QStringLiteral("液压泵")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("Pump")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_valve_directional.svg"), QStringLiteral("换向阀")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("DirectionalValve")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_valve_relief.svg"), QStringLiteral("溢流阀")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicComponents"), QStringLiteral("ReliefValve")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_hyd_chamber.svg"), QStringLiteral("液压容腔节点")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("hydraulicNodes"), QStringLiteral("Chamber")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_elec_motor.svg"), QStringLiteral("伺服电机")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("electricMotors")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_power_supply.svg"), QStringLiteral("直流电源")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("powerSupplies")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_inverter.svg"), QStringLiteral("伺服逆变器")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("inverters")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_eha_actuator.svg"), QStringLiteral("电液作动器 EHA")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("ehaActuators")); });
                QObject::connect(mpSub->addAction(iconRes("Motion/mp_ema_actuator.svg"), QStringLiteral("机电作动器 EMA")), &QAction::triggered, menu, [hub] { hub->openNewExtendedEntity(QStringLiteral("emaActuators")); });
                MechMainWindow::ThemeManager::applyMenuStyle(mpSub);
                menu->insertMenu(firstKeptAction, mpSub);

                insertAct("Motion/mp_schematic.svg", QStringLiteral("打开机电液二维原理图…"), [hub] { hub->showMultiphysicsSchematic(false); });
                insertAct("BrowserTree/motion_solveParentItem.png", QStringLiteral("新建求解方案…"), [hub] { hub->openNewScenario(); });
                menu->insertSeparator(firstKeptAction);
                insertAct("homepage/daoru3x.png", QStringLiteral("导入运动数据 (*.motion.json)…"), [hub] { hub->importMotionJsonInteractive(); });
                insertAct("homepage/daochu3x.png", QStringLiteral("导出运动数据 (*.motion.json)…"), [hub] { hub->exportMotionJsonInteractive(); });
                menu->insertSeparator(firstKeptAction);

                Q_UNUSED(treeView);
                Q_UNUSED(modelID);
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
                QAction* a = menu->addAction(iconRes("xuanzequanbu.png"), QStringLiteral("一键生成全部运动体"));
                QObject::connect(a, &QAction::triggered, menu, [hub] { hub->createBodiesOneKey(false); });
                QAction* b = menu->addAction(iconRes("Motion/bodyBatch.png"), QStringLiteral("批量定义运动体…"));
                QObject::connect(b, &QAction::triggered, menu, [hub] { hub->openBodyBatch(); });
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
                QAction* actMove = menu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("设为活动运动体"));
                QObject::connect(actMove, &QAction::triggered, menu, [hub, phyIDs] { hub->createBodiesOneKey(false, phyIDs); });
                QAction* actFix = menu->addAction(iconRes("Motion/FixedDeputy.png"), QStringLiteral("设为固定运动体"));
                QObject::connect(actFix, &QAction::triggered, menu, [hub, phyIDs] { hub->createBodiesOneKey(true, phyIDs); });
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
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(tj));
                }
                break;
            case MxFunctions::Motion_DriveChildItem:
                if (phyID >= 0)
                {
                    auto* drive = rec.drives.getData(phyID);
                    const int tj = MechMainWindow::mMotionRefMap::get(
                        MxFunctions::Physical_MotionDrive, phyID, MxFunctions::Physical_MotionJoint);
                    if (drive && drive->getTargetType() == MxFunctions::DriveTargetType::Joint && tj >= 0)
                        outShowSymbols.push_back(QStringLiteral("motionJoint_%1").arg(tj));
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
            case MxFunctions::Motion_AnimationChildItem:
                for (int id : rec.springs.getAllIDs())
                    outShowSymbols.push_back(QStringLiteral("motionSpring_%1").arg(id));
                break;
            default:
                break;
            }
        }

        void onTreeSelectionUpdated(int /*modelID*/, const QList<mItemKey>& /*selectedKeys*/) override
        {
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
                const auto bodySet = MechMainWindow::mMotionRefMap::getSet(MxFunctions::Physical_Part, pid, MxFunctions::Physical_MotionBody);
                for (int bid : bodySet)
                {
                    proxy->getMapRelationManager().deleteMapRelation(
                        {MxFunctions::Physical_MotionBody, bid},
                        {MxFunctions::Physical_Part, pid});
                    rec.extDoc.bodyPartBindings[bid].removeAll(pid);
                }
            }
            syncRecordToDocument(md, rec);
            queueSubtreeRefresh();
        }

        void onModelCleared(int oldModelID, int newModelID) override
        {
            MotionPanelHub::instance()->uneditAll(false);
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
            MotionPanelHub::instance()->uneditAll(false);
            MotionModelStore::instance().removeModel(modelID);
        }

    private:
        void installModelHooks(QTreeView* treeView,
                               MechPreData::mTreeModel* treeModel,
                               MechPreData::mTreeProxyModel* proxyModel)
        {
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

            if (isCreate && !existingItem)
            {
                m_inTreeUpdate = true;
                MechPreData::mTreeItem* grp = ensureMotionGroupItem(m_lastTreeModel, modelID, parentType);
                if (!grp)
                {
                    m_inTreeUpdate = false;
                    return;
                }
                auto* childItem = makeItem(modelID, childType, wantedName, id, wantedIcon);
                if (childType == MxFunctions::Motion_ScenarioChildItem)
                    childItem->setCaseID(id);
                m_lastTreeModel->appendChildren(grp, childItem);
                if (childType == MxFunctions::Motion_ScenarioChildItem)
                    appendScenarioLeavesIfMissing(m_lastTreeModel, modelID, id, childItem);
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
                    auto* childItem = makeItem(modelID, MxFunctions::Motion_MovingBodyChildItem, wantedName, id, wantedIcon);
                    newChildren.push_back(childItem);
                    lastItem = childItem;
                }
            }
            if (!newChildren.isEmpty())
                m_lastTreeModel->appendChildren(grp, std::move(newChildren));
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

            for (const auto& sp : motionGroupSpecs())
            {
                QVector<MechPreData::mTreeItem*> children;
                for (const QString& col : sp.collections)
                {
                    int actualChildType = sp.defaultChildType;
                    if (col == QLatin1String("importedMnfBodies")) actualChildType = ExtTree_MnfFlexChild;
                    else if (col == QLatin1String("bodyDrives")) actualChildType = ExtTree_BodyDriveChild;
                    else if (col == QLatin1String("softStops")) actualChildType = ExtTree_SoftStopChild;
                    else if (col == QLatin1String("tensionCables")) actualChildType = ExtTree_TensionCableChild;

                    for (const auto& v : doc.collection(col))
                    {
                        const auto row = v.toObject();
                        const int id = row.value("id").toInt(-1);
                        if (id < 0)
                            continue;
                        children.push_back(makeItem(modelID, actualChildType, row.value("name").toString(), id, entityIconPath(col, row)));
                    }
                }

                mItemKey gk;
                gk._modelID = modelID;
                gk._treeType = sp.parentType;
                gk._phyID = 0;
                MechPreData::mTreeItem* grp = treeModel->treeItemFromKey(gk);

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
                    treeModel->appendChildren(grp, std::move(children));
                    expandTreeItemInView(treeView, treeModel, grp);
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

            for (const auto& v : doc.collection("scenarios"))
            {
                const auto row = v.toObject();
                const int sid = row.value("id").toInt(-1);
                if (sid < 0)
                    continue;
                auto* scenItem = makeItem(modelID, MxFunctions::Motion_ScenarioChildItem, row.value("name").toString(), sid,
                                          iconResPath("BrowserTree/motion_solveParentItem.png"));
                scenItem->setCaseID(sid);
                treeModel->appendChildren(scenGroup, scenItem);
                appendScenarioLeavesIfMissing(treeModel, modelID, sid, scenItem);
                expandTreeItemInView(treeView, treeModel, scenItem);
            }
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
                clearRefFields(QStringLiteral("tensionCables"), {QStringLiteral("bodyIId"), QStringLiteral("bodyJId")});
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

            const auto physType = physicalTypeForTreeType(treeType);
            if (physType != MxFunctions::Physical_Error)
            {
                QJsonObject extFields = rec.extDoc.entity(col, phyID);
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
                    }
                    syncRecordToDocument(md, rec);
                    setRecordExtensionFields(md, rec, col, newId, extFields);
                    populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                    mItemKey newKey{modelID, treeType, newId};
                    if (m_lastTreeModel)
                    {
                        if (auto* copiedItem = m_lastTreeModel->treeItemFromKey(newKey))
                            selectTreeItemInView(m_lastTreeView, m_lastTreeModel, copiedItem);
                    }
                    MotionPanelHub::instance()->openEntityByCollection(col, newId);
                }
            }
            else
            {
                QJsonObject copyRow = rec.extDoc.entity(col, phyID);
                if (copyRow.isEmpty())
                    return;
                const int newId = nextExtendedEntityId(rec.extDoc, col);
                copyRow.insert("id", newId);
                copyRow.insert("name", makeUniqueExtendedCopyName(rec.extDoc, col, copyRow.value("name").toString()));
                if (col == QLatin1String("importedMnfBodies"))
                {
                    copyRow.insert("targetBodyId", -1);
                    copyRow.insert("jointBindings", QJsonObject{});
                }
                upsertExtendedEntity(md, rec, col, copyRow);
                populateModelTree(m_lastTreeView, m_lastTreeModel, md, modelID);
                mItemKey newKey{modelID, treeType, newId};
                if (m_lastTreeModel)
                {
                    if (auto* copiedItem = m_lastTreeModel->treeItemFromKey(newKey))
                        selectTreeItemInView(m_lastTreeView, m_lastTreeModel, copiedItem);
                }
                MotionPanelHub::instance()->openEntityByCollection(col, newId);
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

            const auto physType = physicalTypeForTreeType(treeType);
            for (int id : phyIDs)
            {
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

                if (physType != MxFunctions::Physical_Error)
                    proxy->deleteByPhysicalType(physType, id);
                else
                {
                    removeExtendedEntity(md, rec, col, id);
                    cleanDanglingExtendedReferences(rec.extDoc, col, id);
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
            scheduleMotionExeSelfTestIfRequested(
                m_mainWindow,
                m_ribbonHost,
                [this](bool hideDisabled) { applyPlannedFeatureVisibility(hideDisabled); });
        }

        void onMainWindowCreated(QMainWindow* mainWindow, MechMainWindow::IRibbonHost* ribbonHost) override
        {
            if (!ribbonHost)
                return;

            m_mainWindow = mainWindow;
            m_ribbonHost = ribbonHost;

            // 0) 产品窗口标题与关于弹窗品牌信息（对齐原多体工作台 MxSim.Motion V1.0 与多体专属横幅图）
            if (mainWindow && MAppConfiguration::mAppConfiguration::getInstance()->_softwareName.isEmpty())
            {
                mainWindow->setWindowTitle(QStringLiteral("MxSim.Motion V1.0"));
            }
            ribbonHost->setAboutBranding(
                QStringLiteral("关于MxSim.Motion"),
                QStringLiteral("关于MxSim.Motion"),
                QStringLiteral("产品名称:MxSim.Motion多体动力学仿真软件\n版本号:V1.0\n发布时间：2026年01月01日\n版权所有：湖南迈曦软件有限责任公司\n公司官网：https://mxcae.com/"),
                QStringLiteral("　　迈曦软件成立于2020年8月10日，是由湖南大学通过科技成果转化的一家致力于工业CAE软件开发和技术服务的国家高新技术企业、国家科技型中小企业、湖南省专精特新中小企业。公司获得中车、三一、深创投等行业龙头企业战略投资。公司推出了多款面向复杂产品分析和设计的CAE工业软件MxSim、MxDesign、MxCloud、MxEdu，形成了“仿真+设计+云服务+教育”的多层次产品体系，为我国民用和军用复杂装备产品设计提供工程计算软件支撑。"));

            if (auto* ribbonWidget = dynamic_cast<QWidget*>(ribbonHost))
            {
                const QPixmap motionAboutPic(QStringLiteral(":/mMainWidgets/Icon/关于_Motion.png"));
                if (!motionAboutPic.isNull())
                {
                    for (auto* dlg : ribbonWidget->findChildren<QDialog*>())
                    {
                        if (!dlg || dlg->windowTitle() != QStringLiteral("关于MxSim.Motion"))
                            continue;
                        for (auto* lbl : dlg->findChildren<QLabel*>())
                        {
                            if (lbl && lbl->pixmap() && !lbl->pixmap()->isNull())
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

            // 完整规划版 20 页签顺序（对齐原版 MotionRibbon：含航空、车辆、传动、机器人、振动耐久、设计分析、自动化等规划页）
            m_managedMotionPages = QStringList{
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

            // 1) 顶部“文件”菜单与“主页 / 显示 / 选择”隐式结构项精简（对齐原多体工作台口径）
            if (QMenu* fileMenu = ribbonHost->fileMenu())
            {
                for (QAction* act : fileMenu->actions())
                {
                    if (act && act->text().trimmed() == QStringLiteral("后处理"))
                        act->setVisible(false);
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
                QObject::connect(impMenu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("运动数据 (*.motion.json / *.mxmotion)…")),
                                 &QAction::triggered, this, [hub] { hub->importMotionJsonInteractive(); });
                QObject::connect(impMenu->addAction(iconRes("Motion/mnf.png"), QStringLiteral("外部模态中性文件 (*.mnf)…")),
                                 &QAction::triggered, this, [hub] { hub->importMnf(); });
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
                QObject::connect(expMenu->addAction(iconRes("Motion/movingBody.png"), QStringLiteral("运动数据 (*.motion.json)…")),
                                 &QAction::triggered, this, [hub] { hub->exportMotionJsonInteractive(); });
                QObject::connect(expMenu->addAction(iconRes("BrowserTree/motion_solveParentItem.png"), QStringLiteral("特征载荷工况…")),
                                 &QAction::triggered, this, [hub] { hub->openNativeLoadExportPanel(); });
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
                homeFiles->updateLayout();
            }

            // 主页 -> 创建组：隐藏隐式结构“分析 / 集合 / 优化”，仅保留通用“单位 / 剖面”
            if (auto* homeCreate = ribbonHost->homeGroup(1))
            {
                static const QSet<QString> kHiddenHomeCreateBtns{
                    QStringLiteral("分析"),
                    QStringLiteral("集合"),
                    QStringLiteral("优化")
                };
                for (auto* btn : homeCreate->findChildren<QToolButton*>())
                {
                    if (btn && kHiddenHomeCreateBtns.contains(btn->text().trimmed()))
                        btn->setVisible(false);
                }
                homeCreate->updateLayout();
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
            addPlannedGroup(QStringLiteral("柔性体"), QStringLiteral("模态与降阶"), "Motion/mnf.png",
                            {"MNF 生成向导", "模态参与度", "有效模态质量", "预应力模态"});
            addPlannedGroup(QStringLiteral("柔性体"), QStringLiteral("柔性单元"), "Motion/beam.png",
                            {"ANCF 梁", "应力恢复"});
            addPlannedGroup(QStringLiteral("柔性体"), QStringLiteral("有限元模型与结果接口"), "Motion/mnf.png",
                            {"Abaqus 接口", "ANSYS 接口", "Nastran 模型接口"});

            // 4) 运动副与约束页
            ribbonHost->createRibbonPage(QStringLiteral("运动副与约束"));
            if (auto* grpJoints = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("基本运动副")))
            {
                addBtn(grpJoints, QStringLiteral("旋转副"), "Motion/joint_revolute.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Revolute); }, 0, 0, true);
                addBtn(grpJoints, QStringLiteral("移动副"), "Motion/joint_prismatic.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Translational); }, 0, 1, true);
                addBtn(grpJoints, QStringLiteral("柱面副"), "Motion/joint_cylindrical.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Cylindrical); }, 0, 2, true);
                addBtn(grpJoints, QStringLiteral("球面副"), "Motion/joint_spherical.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Spherical); }, 0, 3, true);

                addBtn(grpJoints, QStringLiteral("固定副"), "Motion/joint_fixed.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Fixed); }, 0, 4, false);
                addBtn(grpJoints, QStringLiteral("万向节"), "Motion/joint_universal.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Universal); }, 1, 4, false);
                addBtn(grpJoints, QStringLiteral("恒速副"), "Motion/joint_cv.png", [hub] { hub->openNewJoint(MxFunctions::JointType::ConstantVelocity); }, 0, 5, false);
                addBtn(grpJoints, QStringLiteral("螺纹副"), "Motion/joint_screw.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Screw); }, 1, 5, false);
                addBtn(grpJoints, QStringLiteral("平面副"), "Motion/joint_planar.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Planar); }, 0, 6, false);
                addBtn(grpJoints, QStringLiteral("点线副"), "Motion/joint_pointLine.png", [hub] { hub->openNewJoint(MxFunctions::JointType::PointLine); }, 1, 6, false);
                addBtn(grpJoints, QStringLiteral("点面副"), "Motion/joint_pointPlane.png", [hub] { hub->openNewJoint(MxFunctions::JointType::PointPlane); }, 0, 7, false);
                grpJoints->updateLayout();
            }
            if (auto* grpGeoC = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("几何约束")))
            {
                addBtn(grpGeoC, QStringLiteral("点在面上副"), "Motion/joint_pointOnSurface.png", [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnSurface); }, 0, 0, false);
                addBtn(grpGeoC, QStringLiteral("点在线上副"), "Motion/joint_pointOnCurve.png", [hub] { hub->openNewJoint(MxFunctions::JointType::PointOnCurve); }, 1, 0, false);
                addBtn(grpGeoC, QStringLiteral("线在线上副"), "Motion/joint_curveOnCurve.png", [hub] { hub->openNewJoint(MxFunctions::JointType::CurveOnCurve); }, 0, 1, false);
                addBtn(grpGeoC, QStringLiteral("平行约束"), "Motion/joint_parallel.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Parallel); }, 1, 1, false);
                addBtn(grpGeoC, QStringLiteral("垂直约束"), "Motion/joint_perpendicular.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Perpendicular); }, 0, 2, false);
                addBtn(grpGeoC, QStringLiteral("方向约束"), "Motion/joint_direction.png", [hub] { hub->openNewJoint(MxFunctions::JointType::Direction); }, 1, 2, false);
                grpGeoC->updateLayout();
            }
            if (auto* grpCpl = ribbonHost->addGroup(QStringLiteral("运动副与约束"), QStringLiteral("耦合副")))
            {
                addBtn(grpCpl, QStringLiteral("齿轮副"), "Motion/coupling_gear.png", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Gear); }, 0, 0, true);
                addBtn(grpCpl, QStringLiteral("齿轮齿条副"), "Motion/coupling_gearRack.png", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::GearRack); }, 0, 1, true);
                addBtn(grpCpl, QStringLiteral("线缆副"), "Motion/coupling_cable.png", [hub] { hub->openNewCoupling(MxFunctions::CouplingType::Cable); }, 0, 2, true);
                addPlannedBtn(grpCpl, QStringLiteral("凸轮副"), "Motion/coupling_cam.svg", 0, 3, true);
                grpCpl->updateLayout();
            }

            // 5) 驱动页（按控制物理量区分图标）
            ribbonHost->createRibbonPage(QStringLiteral("驱动"));
            if (auto* grpJDrv = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动副驱动")))
            {
                addBtn(grpJDrv, QStringLiteral("位置驱动"), "Motion/drive.png", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Position); }, 0, 0, true);
                addBtn(grpJDrv, QStringLiteral("速度驱动"), "Motion/sensor_velocity.png", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Velocity); }, 0, 1, true);
                addBtn(grpJDrv, QStringLiteral("力/力矩驱动"), "Motion/force_torque.png", [hub] { hub->openNewDrive(MxFunctions::DriveTargetType::Joint, MechMotionData::DriveControlMode::Force); }, 0, 2, true);
                addPlannedBtn(grpJDrv, QStringLiteral("加速度驱动"), "Motion/sensor_acceleration.png", 0, 3, true);
                grpJDrv->updateLayout();
            }
            if (auto* grpBDrv = ribbonHost->addGroup(QStringLiteral("驱动"), QStringLiteral("运动体驱动")))
            {
                addBtn(grpBDrv, QStringLiteral("平移位移"), "Motion/joint_prismatic.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearPosition")); }, 0, 0, false);
                addBtn(grpBDrv, QStringLiteral("线速度"), "Motion/direction.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("LinearSpeed")); }, 1, 0, false);
                addBtn(grpBDrv, QStringLiteral("转角"), "Motion/joint_revolute.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationAngle")); }, 0, 1, false);
                addBtn(grpBDrv, QStringLiteral("角速度"), "Motion/rotaryJoint.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("RotationSpeed")); }, 1, 1, false);
                addBtn(grpBDrv, QStringLiteral("六自由度位姿"), "Motion/parallel.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("bodyDrives"), QStringLiteral("Pose")); }, 0, 2, true);
                grpBDrv->updateLayout();
            }

            // 6) 连接与力元页
            ribbonHost->createRibbonPage(QStringLiteral("连接与力元"));
            if (auto* grpSpr = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("柔性连接")))
            {
                addBtn(grpSpr, QStringLiteral("体点弹簧"), "Motion/force_spring.png", [hub] { hub->openNewSpring(MechMotionData::SpringType::BodyPoint); }, 0, 0, false);
                addBtn(grpSpr, QStringLiteral("拉压弹簧"), "Motion/tcSpring.png", [hub] { hub->openNewSpring(MechMotionData::SpringType::Translational); }, 1, 0, false);
                addBtn(grpSpr, QStringLiteral("扭转弹簧"), "Motion/torsionSpring.png", [hub] { hub->openNewSpring(MechMotionData::SpringType::Torsional); }, 0, 1, false);
                addBtn(grpSpr, QStringLiteral("衬套"), "Motion/bush.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Bushing); }, 1, 1, false);
                addBtn(grpSpr, QStringLiteral("止挡"), "Motion/force_uni.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("softStops")); }, 0, 2, false);
                addBtn(grpSpr, QStringLiteral("只拉绳索"), "Motion/coupling_cable.png", [hub] { hub->openNewExtendedEntity(QStringLiteral("tensionCables")); }, 1, 2, false);
                addPlannedBtn(grpSpr, QStringLiteral("梁单元"), "Motion/beam.png", 0, 3, false);
                addPlannedBtn(grpSpr, QStringLiteral("轴承"), "Motion/axletree.png", 1, 3, false);
                grpSpr->updateLayout();
            }
            if (auto* grpLoads = ribbonHost->addGroup(QStringLiteral("连接与力元"), QStringLiteral("加载力")))
            {
                addBtn(grpLoads, QStringLiteral("矢量力"), "Motion/force_vector.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Force); }, 0, 0, false);
                addBtn(grpLoads, QStringLiteral("矢量力矩"), "Motion/force_torque.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::Torque); }, 0, 1, false);
                addBtn(grpLoads, QStringLiteral("三点力"), "Motion/force_tri.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriForce); }, 0, 2, false);
                addBtn(grpLoads, QStringLiteral("三点力矩"), "Motion/force_tri_torque.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::TriTorque); }, 0, 3, false);
                addBtn(grpLoads, QStringLiteral("标量力"), "Motion/force.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarForce); }, 0, 4, false);
                addBtn(grpLoads, QStringLiteral("标量力矩"), "Motion/moment.png", [hub] { hub->openNewVectorForce(MechMotionData::VectorLoadType::ScalarTorque); }, 0, 5, false);
                addBtn(grpLoads, QStringLiteral("接触力"), "Motion/contact.png", [hub] { hub->openNewContact(); }, 0, 6, false);

                addPlannedBtn(grpLoads, QStringLiteral("重力"), "Motion/force_gravity.png", 1, 0, false);
                addPlannedBtn(grpLoads, QStringLiteral("力场"), "Motion/force_field.png", 1, 1, false);
                addPlannedBtn(grpLoads, QStringLiteral("一般作用力"), "Motion/force_general.png", 1, 2, false);
                addPlannedBtn(grpLoads, QStringLiteral("线性弹簧阻尼"), "Motion/force_spring.png", 1, 3, false);
                addPlannedBtn(grpLoads, QStringLiteral("轮胎力"), "Motion/force_tire.png", 1, 4, false);
                addPlannedBtn(grpLoads, QStringLiteral("电磁力"), "Motion/electromagnetism.png", 1, 5, false);
                addPlannedBtn(grpLoads, QStringLiteral("自定义力"), "Motion/custom.png", 1, 6, false);
                grpLoads->updateLayout();
            }

            // 7) 传感与控制页
            ribbonHost->createRibbonPage(QStringLiteral("传感与控制"));
            if (auto* grpSen = ribbonHost->addGroup(QStringLiteral("传感与控制"), QStringLiteral("传感器")))
            {
                addBtn(grpSen, QStringLiteral("体位移"), "Motion/sensor_displacement.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyDisplacement); }, 0, 0, false);
                addBtn(grpSen, QStringLiteral("体速度"), "Motion/sensor_velocity.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyVelocity); }, 1, 0, false);
                addBtn(grpSen, QStringLiteral("体加速度"), "Motion/sensor_acceleration.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::BodyAcceleration); }, 0, 1, false);
                addBtn(grpSen, QStringLiteral("关节反力"), "Motion/sensor_jointReaction.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::JointReaction); }, 1, 1, false);
                addBtn(grpSen, QStringLiteral("驱动输出"), "Motion/sensor_driveActuation.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::DriveActuation); }, 0, 2, false);
                addBtn(grpSen, QStringLiteral("距离"), "Motion/sensor_distance.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Distance); }, 1, 2, false);
                addBtn(grpSen, QStringLiteral("角度"), "Motion/sensor_angle.png", [hub] { hub->openNewSensor(MechMotionData::SensorType::Angle); }, 0, 3, false);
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

            // 9) 求解页
            ribbonHost->createRibbonPage(QStringLiteral("求解"));
            if (auto* grpSolve = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("求解")))
            {
                addBtn(grpSolve, QStringLiteral("新建求解方案"), "BrowserTree/motion_solveParentItem.png", [hub] { hub->openNewScenario(); }, 0, 0, true);
                addBtn(grpSolve, QStringLiteral("立即求解"), "Motion/solve.png", [solver, mainWindow] { solver->startSolve(-1, mainWindow); }, 0, 1, true);
                addBtn(grpSolve, QStringLiteral("停止求解"), "BrowserTree/shanchu.png", [solver] { solver->stopSolve(); }, 0, 2, true);
                grpSolve->updateLayout();
            }
            if (auto* grpDiag = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("工况与检查")))
            {
                addBtn(grpDiag, QStringLiteral("约束自由度诊断"), "Motion/joint_fixed.png", [solver, mainWindow] { solver->showDiagnosticsDialog(mainWindow, -1, QStringLiteral("约束与自由度")); }, 0, 0, true);
                addBtn(grpDiag, QStringLiteral("全模型检查"), "Motion/mp_circuit_check.svg", [solver, mainWindow] { solver->showDiagnosticsDialog(mainWindow, -1, QString()); }, 0, 1, true);
                addPlannedBtn(grpDiag, QStringLiteral("工况库"), "Motion/concurrent.png", 0, 2, false);
                addPlannedBtn(grpDiag, QStringLiteral("模板向导"), "Motion/aircraftReport.png", 1, 2, false);
                grpDiag->updateLayout();
            }
            addPlannedGroup(QStringLiteral("求解"), QStringLiteral("分析工具"), "Motion/solve.png",
                            {"准静态分析", "线性化", "线性动力学", "频率响应"});

            // 10) 运动结果页（独立于底座 PostWindow 的“结果”页，在三维前处理视口下始终可用）
            ribbonHost->createRibbonPage(QStringLiteral("运动结果"));
            if (auto* grpRes = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("动画云图与曲线")))
            {
                addBtn(grpRes, QStringLiteral("动画与柔性云图"), "post/animation.png", [hub] { hub->openAnimation(); }, 0, 0, true);
                addBtn(grpRes, QStringLiteral("结果曲线"), "BrowserTree/motion_curveChildItem.png", [hub] { hub->openCurvePanel(); }, 0, 1, true);
                grpRes->updateLayout();
            }
            if (auto* grpExp = ribbonHost->addGroup(QStringLiteral("运动结果"), QStringLiteral("载荷传递与数据导出")))
            {
                addBtn(grpExp, QStringLiteral("载荷与工况导出"), "Motion/mech_electro_export.png", [hub] { hub->openNativeLoadExportPanel(); }, 0, 0, true);
                addBtn(grpExp, QStringLiteral("导入特征工况载荷"), "homepage/daoru3x.png", [hub] { hub->openLoadImportPanel(); }, 0, 1, true);
                grpExp->updateLayout();
            }
            addPlannedGroup(QStringLiteral("运动结果"), QStringLiteral("结果分析"), "BrowserTree/motion_curveChildItem.png",
                            {"速度云图", "加速度云图", "应力云图", "多工况对比", "频谱分析"});
            addPlannedGroup(QStringLiteral("运动结果"), QStringLiteral("交换与报告"), "Motion/aircraftReport.png",
                            {"Excel 接口", "MATLAB 接口", "分析报告"});

            // 11) 航空页（原规划行业模块）
            addPlannedGroup(QStringLiteral("航空"), QStringLiteral("起落架"), "Motion/undercart.png",
                            {"起落架模板", "收放序列", "上锁与下锁", "应急放下", "转向机构"});
            addPlannedGroup(QStringLiteral("航空"), QStringLiteral("着陆与滑行"), "Motion/force_tire.png",
                            {"落震", "着陆工况", "滑行工况", "摆振速度扫描"});
            addPlannedGroup(QStringLiteral("航空"), QStringLiteral("舱门"), "Motion/rotaryJoint.png",
                            {"舱门模板", "开关门顺序", "舱门联动", "密封条", "舱压载荷"});
            addPlannedGroup(QStringLiteral("航空"), QStringLiteral("报告"), "Motion/aircraftReport.png",
                            {"报告生成"});

            // 12) 车辆页（原规划行业模块）
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("悬架"), "Motion/force_spring.png",
                            {"悬架试验台模板", "悬架 K&C"});
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("轮胎"), "Motion/force_tire.png",
                            {"轮胎力学", "轮胎–地面接触"});
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("路面"), "Motion/pavement.png",
                            {"路面定义", "路面不平度"});
            addPlannedGroup(QStringLiteral("车辆"), QStringLiteral("整车分析"), "Motion/automobileReport.png",
                            {"平顺性", "操纵稳定性", "制动"});

            // 13) 传动页（原规划行业模块；基础齿轮副/齿条副统一在“运动副与约束”页定义，避免跨页重复）
            addPlannedGroup(QStringLiteral("传动"), QStringLiteral("传动建模"), "Motion/GearPair.png",
                            {"齿轮传动模板", "带传动模板", "链传动模板"});
            addPlannedGroup(QStringLiteral("传动"), QStringLiteral("传动分析"), "Motion/GearPair.png",
                            {"传递误差", "传动载荷", "传动效率"});

            // 14) 机器人页（原规划行业模块）
            addPlannedGroup(QStringLiteral("机器人"), QStringLiteral("伺服机械臂"), "Motion/rotaryJoint.png",
                            {"机械臂模板", "轨迹定义", "末端定位", "末端挠度"});
            addPlannedGroup(QStringLiteral("机器人"), QStringLiteral("足式机器人"), "Motion/contact.png",
                            {"足地接触", "稳定性分析"});

            // 15) 振动耐久页（原规划分析模块）
            addPlannedGroup(QStringLiteral("振动耐久"), QStringLiteral("振动分析"), "BrowserTree/motion_curveChildItem.png",
                            {"系统模态", "振动传递", "功率谱密度（PSD）", "阶次分析"});
            addPlannedGroup(QStringLiteral("振动耐久"), QStringLiteral("耐久分析"), "Motion/aircraftReport.png",
                            {"载荷谱", "应力时程", "疲劳分析", "试验数据关联"});

            // 16) 设计分析页（原规划优化与不确定性模块）
            addPlannedGroup(QStringLiteral("设计分析"), QStringLiteral("设计变量"), "Motion/controlInput.png",
                            {"设计变量", "目标与约束"});
            addPlannedGroup(QStringLiteral("设计分析"), QStringLiteral("设计分析"), "BrowserTree/motion_curveChildItem.png",
                            {"试验设计", "灵敏度分析", "设计优化"});
            addPlannedGroup(QStringLiteral("设计分析"), QStringLiteral("不确定性"), "Motion/aircraftReport.png",
                            {"蒙特卡洛分析", "公差分析"});

            // 17) 自动化页（原规划脚本与联合仿真模块）
            addPlannedGroup(QStringLiteral("自动化"), QStringLiteral("脚本与宏"), "Motion/custom.png",
                            {"脚本控制台", "宏录制", "宏回放"});
            addPlannedGroup(QStringLiteral("自动化"), QStringLiteral("参数化"), "Motion/controlInput.png",
                            {"参数表", "参数关联"});
            addPlannedGroup(QStringLiteral("自动化"), QStringLiteral("批量工况"), "Motion/concurrent.png",
                            {"批量求解", "任务队列", "并行运行"});
            addPlannedGroup(QStringLiteral("自动化"), QStringLiteral("联合仿真接口"), "Motion/electromechanicalCoupling.png",
                            {"导入 FMU（ME）", "导出 FMU（CS）", "协同变量", "协同诊断"});

            // 按 MotionFeatureVisibilityConfig 中的显隐判断开关应用禁用规划功能显隐，并在左上角“视图”菜单挂载即时切换项
            const bool initialHideDisabled = shouldHideDisabledPlannedFeatures();
            applyPlannedFeatureVisibility(initialHideDisabled);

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

        MotionTreeContributor* m_treeContributor = nullptr;
        QPointer<QMainWindow> m_mainWindow;
        MechMainWindow::IRibbonHost* m_ribbonHost = nullptr;
        QStringList m_managedMotionPages;
        QVector<QPointer<QToolButton>> m_plannedDisabledButtons;
        QPointer<QAction> m_hideDisabledAction;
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
