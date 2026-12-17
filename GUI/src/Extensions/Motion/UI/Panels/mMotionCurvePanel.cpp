#pragma execution_character_set("utf-8")

#include "mMotionCurvePanel.h"
#include "MotionMediaExporter.h"
#include "MotionReportBuilderDialog.h"
#include "MotionModelStore.h"
#include "MotionJsonBridge.h"
#include "MotionPanelHub.h"
#include "MotionUiHelpers.h"
#include "MotionWorkbenchSignals.h"
#include "mCurveNameLabel.h"
#include "mMotionAnimationPanel.h"
#include "mMotionPickerActivate.h"
#include "mMotionResultQueryService.h"
#include "mPanelHostProvider.h"
#include "PickCommonFunction.h"
#include "mGetSetTypeTemplate.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mAppConfiguration.h"
#include "mGlobalSignals.h"
#include "mMechGlobalSignals.h"

#include "mViewportModelManager.h"

#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QTextStream>
#include <QColorDialog>
#include <QMessageBox>
#include <qwt_plot.h>
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMotionScenario.h"
#include "mMotionScenarioManager.h"
#include "mMotionMarkerManager.h"
#include "mMotionBodyManager.h"
#include "mMotionJointManager.h"
#include "mMotionCouplingManager.h"
#include "mMotionCouplingBase.h"
#include "mMotionDriveManager.h"
#include "mMotionMarker.h"
#include "mMotionBody.h"
#include "mMotionJointBase.h"
#include "mMotionDriveBase.h"
#include "mMotionSensorBase.h"
#include "mMotionDriveSensor.h"
#include "mMotionSensorManager.h"
#include "mMotionControllerManager.h"
#include "mMotionControllerBase.h"
#include "mMotionContactManager.h"
#include "mMotionContact.h"

#include "mCurveWindow.h"
#include "mPlotView.h"
#include "mPlotBasic.h"
#include "mPlotViewStyleWidget.h"
#include "mDockLayoutManager.h"

#include <QHeaderView>
#include <QPainter>
#include <QCoreApplication>
#include <QScopedValueRollback>
#include <QSet>

#include <algorithm>
#include <limits>
#include <tuple>

using namespace MechMotionData;

namespace
{
    constexpr int nativeChannelRole = Qt::UserRole + 1;
    constexpr int objectSourceTypeRole = Qt::UserRole + 2;
    constexpr int objectRawNameRole = Qt::UserRole + 3;
    constexpr int kCustomChannelGroupCode = -200;

    QString friendlyNativeVariableLabel(const QString& variable)
    {
        static const QHash<QString, QString> kLabels = {
            // 接触
            {QStringLiteral("NormalForce"), QStringLiteral("法向接触力")},
            {QStringLiteral("FrictionForce"), QStringLiteral("切向摩擦力")},
            {QStringLiteral("ContactForce"), QStringLiteral("接触合力")},
            {QStringLiteral("Penetration"), QStringLiteral("最大穿透深度")},
            // 运动学（节点J及通用）
            {QStringLiteral("Position"), QStringLiteral("位置")},
            {QStringLiteral("Displacement"), QStringLiteral("位移增量")},
            {QStringLiteral("Velocity"), QStringLiteral("速度")},
            {QStringLiteral("Acceleration"), QStringLiteral("加速度")},
            {QStringLiteral("Rotation"), QStringLiteral("角度")},
            {QStringLiteral("AngularVelocity"), QStringLiteral("角速度")},
            {QStringLiteral("AngularAcceleration"), QStringLiteral("角加速度")},
            {QStringLiteral("PositionJ"), QStringLiteral("节点J 位置")},
            {QStringLiteral("DisplacementJ"), QStringLiteral("节点J 位移增量")},
            {QStringLiteral("VelocityJ"), QStringLiteral("节点J 速度")},
            {QStringLiteral("AccelerationJ"), QStringLiteral("节点J 加速度")},
            {QStringLiteral("RotationJ"), QStringLiteral("节点J 角度")},
            {QStringLiteral("AngularVelocityJ"), QStringLiteral("节点J 角速度")},
            {QStringLiteral("AngularAccelerationJ"), QStringLiteral("节点J 角加速度")},
            // 约束与驱动
            {QStringLiteral("ReactionForce"), QStringLiteral("全局系基本体反力")},
            {QStringLiteral("ReactionTorque"), QStringLiteral("全局系基本体反力矩")},
            {QStringLiteral("JointReactionForce"), QStringLiteral("副参考系动作体反力")},
            {QStringLiteral("JointReactionTorque"), QStringLiteral("副参考系动作体反力矩")},
            {QStringLiteral("ActuationForce"), QStringLiteral("驱动力")},
            {QStringLiteral("ActuationTorque"), QStringLiteral("驱动力矩")},
            {QStringLiteral("ImposedValue"), QStringLiteral("驱动位移")},
            {QStringLiteral("ImposedSpeed"), QStringLiteral("驱动速度")},
            {QStringLiteral("ImposedAcc"), QStringLiteral("驱动加速度")},
            {QStringLiteral("Coordinate"), QStringLiteral("相对坐标")},
            {QStringLiteral("Rate"), QStringLiteral("相对速率")},
            {QStringLiteral("CoordinateAcceleration"), QStringLiteral("相对加速度")},
            {QStringLiteral("EffortCommand"), QStringLiteral("驱动指令")},
            {QStringLiteral("EffortApplied"), QStringLiteral("实际出力")},
            {QStringLiteral("EffortLimited"), QStringLiteral("限幅状态")},
            // 力元与弹簧
            {QStringLiteral("Magnitude"), QStringLiteral("力/力矩幅值")},
            {QStringLiteral("SignedForce"), QStringLiteral("轴向力/力矩")},
            {QStringLiteral("Deformation"), QStringLiteral("变形量")},
            {QStringLiteral("Speed"), QStringLiteral("速度")},
            {QStringLiteral("Engaged"), QStringLiteral("激活状态")},
            {QStringLiteral("Power"), QStringLiteral("机械功率")},
            {QStringLiteral("MechanicalPower"), QStringLiteral("机械功率")},
            {QStringLiteral("FluidPower"), QStringLiteral("流体功率")},
            {QStringLiteral("ElectricalPower"), QStringLiteral("电功率")},
            {QStringLiteral("LossPower"), QStringLiteral("损耗功率")},
            {QStringLiteral("CopperLoss"), QStringLiteral("铜损")},
            {QStringLiteral("ElasticEnergy"), QStringLiteral("弹性势能")},
            {QStringLiteral("StoredEnergy"), QStringLiteral("储能")},
            {QStringLiteral("PointI"), QStringLiteral("节点I 位置")},
            {QStringLiteral("PointJ"), QStringLiteral("节点J 位置")},
            {QStringLiteral("ForceI"), QStringLiteral("节点I 作用力")},
            {QStringLiteral("ForceJ"), QStringLiteral("节点J 作用力")},
            {QStringLiteral("TorqueI"), QStringLiteral("节点I 作用力矩")},
            {QStringLiteral("TorqueJ"), QStringLiteral("节点J 作用力矩")},
            // 柔性体
            {QStringLiteral("ModalCoordinates"), QStringLiteral("模态坐标")},
            // 机电液
            {QStringLiteral("Pressure"), QStringLiteral("压力")},
            {QStringLiteral("PressureA"), QStringLiteral("A腔压力")},
            {QStringLiteral("PressureB"), QStringLiteral("B腔压力")},
            {QStringLiteral("DeltaPressure"), QStringLiteral("压差")},
            {QStringLiteral("GasPressure"), QStringLiteral("气室压力")},
            {QStringLiteral("Flow"), QStringLiteral("流量")},
            {QStringLiteral("FlowA"), QStringLiteral("A腔流量")},
            {QStringLiteral("FlowB"), QStringLiteral("B腔流量")},
            {QStringLiteral("NetFlow"), QStringLiteral("净流量")},
            {QStringLiteral("Stroke"), QStringLiteral("行程")},
            {QStringLiteral("Force"), QStringLiteral("输出力")},
            {QStringLiteral("Torque"), QStringLiteral("输出力矩")},
            {QStringLiteral("Angle"), QStringLiteral("转角")},
            {QStringLiteral("ControlSignal"), QStringLiteral("控制信号")},
            {QStringLiteral("SpoolPosition"), QStringLiteral("阀芯位移")},
            {QStringLiteral("GasVolume"), QStringLiteral("气腔容积")},
            {QStringLiteral("OilVolume"), QStringLiteral("油腔容积")},
            {QStringLiteral("Current"), QStringLiteral("电流")},
            {QStringLiteral("Voltage"), QStringLiteral("电压")},
            {QStringLiteral("BackEmf"), QStringLiteral("反电动势")},
            {QStringLiteral("BusVoltage"), QStringLiteral("母线电压")},
            {QStringLiteral("OutputVoltage"), QStringLiteral("输出电压")},
            {QStringLiteral("PhaseCurrent"), QStringLiteral("相电流")},
            {QStringLiteral("DcCurrent"), QStringLiteral("直流电流")},
            {QStringLiteral("SourceCurrent"), QStringLiteral("电源电流")},
            {QStringLiteral("LoadCurrent"), QStringLiteral("负载电流")},
            {QStringLiteral("ChopperCurrent"), QStringLiteral("卸荷电流")},
            {QStringLiteral("ModulationIndex"), QStringLiteral("调制比")},
            {QStringLiteral("PumpSpeed"), QStringLiteral("泵转速")},
            {QStringLiteral("MotorSpeed"), QStringLiteral("电机转速")},
            // 柔性线缆与滑轮拉索
            {QStringLiteral("MaxTension"), QStringLiteral("最大张力")},
            {QStringLiteral("MinTension"), QStringLiteral("最小张力")},
            {QStringLiteral("MaxBendingMoment"), QStringLiteral("最大弯矩")},
            {QStringLiteral("MaxEquivalentStress"), QStringLiteral("最大等效应力")},
            {QStringLiteral("EndTensionI"), QStringLiteral("首端张力")},
            {QStringLiteral("EndTensionJ"), QStringLiteral("尾端张力")},
            {QStringLiteral("ClampForceI"), QStringLiteral("首端夹持反力")},
            {QStringLiteral("ClampTorqueI"), QStringLiteral("首端夹持力矩")},
            {QStringLiteral("ClampForceJ"), QStringLiteral("尾端夹持反力")},
            {QStringLiteral("ClampTorqueJ"), QStringLiteral("尾端夹持力矩")},
            {QStringLiteral("TotalLength"), QStringLiteral("总绳长")},
            {QStringLiteral("Extension"), QStringLiteral("弹性伸长量")},
            {QStringLiteral("AnchorForceI"), QStringLiteral("首端锚点拉力")},
            {QStringLiteral("AnchorForceJ"), QStringLiteral("尾端锚点拉力")}
        };
        const auto it = kLabels.find(variable);
        if (it != kLabels.end()) return it.value();
        if (variable.startsWith(QLatin1String("PulleyReaction_")))
            return QStringLiteral("滑轮#%1支反力").arg(variable.mid(15));
        return variable;
    }

    QString sourceGroupLabel(MechMainWindow::mMotionCurvePanel::CurveSourceGroup group)
    {
        using G = MechMainWindow::mMotionCurvePanel::CurveSourceGroup;
        switch (group) {
        case G::Body:          return QStringLiteral("运动体");
        case G::Marker:        return QStringLiteral("标记点");
        case G::FlexBody:      return QStringLiteral("柔性体");
        case G::Joint:         return QStringLiteral("运动副与约束");
        case G::Drive:         return QStringLiteral("驱动");
        case G::Force:         return QStringLiteral("力元");
        case G::Contact:       return QStringLiteral("接触");
        case G::SensorControl: return QStringLiteral("传感与控制");
        case G::Mechatronics:  return QStringLiteral("机电液系统");
        }
        return QStringLiteral("运动体");
    }

    QString subTypeTagForCode(int sourceTypeCode)
    {
        if (sourceTypeCode == MechMainWindow::mMotionCurvePanel::kVirtualGaugeSourceUiCode)
            return QStringLiteral("动应力/应变测点");
        switch (static_cast<MechMotionData::CurveSourceType>(sourceTypeCode)) {
        case CurveSourceType::Joint:              return QStringLiteral("运动副");
        case CurveSourceType::Coupling:           return QStringLiteral("耦合副");
        case CurveSourceType::Drive:              return QStringLiteral("关节驱动");
        case CurveSourceType::BodyDrive:          return QStringLiteral("运动体驱动");
        case CurveSourceType::Spring:             return QStringLiteral("弹簧");
        case CurveSourceType::SoftStop:           return QStringLiteral("止挡");
        case CurveSourceType::TensionCable:       return QStringLiteral("只拉绳索");
        case CurveSourceType::FlexibleCable:      return QStringLiteral("柔性线缆");
        case CurveSourceType::PulleyCable:        return QStringLiteral("滑轮拉索");
        case CurveSourceType::VectorForce:        return QStringLiteral("矢量载荷");
        case CurveSourceType::ScalarForce:        return QStringLiteral("标量力");
        case CurveSourceType::ScalarTorque:       return QStringLiteral("标量力矩");
        case CurveSourceType::ThreePointForce:    return QStringLiteral("三点力");
        case CurveSourceType::ThreePointTorque:   return QStringLiteral("三点力矩");
        case CurveSourceType::Contact:            return QStringLiteral("接触");
        case CurveSourceType::Sensor:             return QStringLiteral("传感器");
        case CurveSourceType::Controller:         return QStringLiteral("控制器");
        case CurveSourceType::AutoFlexBody:       return QStringLiteral("柔性模态");
        case CurveSourceType::ImportedMnfBody:    return QStringLiteral("MNF模态");
        case CurveSourceType::HydraulicCylinder:  return QStringLiteral("液压缸");
        case CurveSourceType::HydraulicMotor:     return QStringLiteral("液压马达");
        case CurveSourceType::HydraulicNode:      return QStringLiteral("液压节点");
        case CurveSourceType::HydraulicComponent: return QStringLiteral("液压元件");
        case CurveSourceType::PowerSupply:        return QStringLiteral("直流电源");
        case CurveSourceType::Inverter:           return QStringLiteral("伺服逆变器");
        case CurveSourceType::ElectricMotor:      return QStringLiteral("伺服电机");
        case CurveSourceType::EhaActuator:        return QStringLiteral("EHA作动器");
        case CurveSourceType::EmaActuator:        return QStringLiteral("EMA作动器");
        default:                                  return {};
        }
    }

    int groupCodeForSourceType(int sourceTypeCode)
    {
        using G = MechMainWindow::mMotionCurvePanel::CurveSourceGroup;
        if (sourceTypeCode == MechMainWindow::mMotionCurvePanel::kVirtualGaugeSourceUiCode)
            return static_cast<int>(G::FlexBody);
        switch (static_cast<MechMotionData::CurveSourceType>(sourceTypeCode)) {
        case CurveSourceType::Body:               return static_cast<int>(G::Body);
        case CurveSourceType::Marker:             return static_cast<int>(G::Marker);
        case CurveSourceType::AutoFlexBody:
        case CurveSourceType::ImportedMnfBody:    return static_cast<int>(G::FlexBody);
        case CurveSourceType::Joint:
        case CurveSourceType::Coupling:           return static_cast<int>(G::Joint);
        case CurveSourceType::Drive:
        case CurveSourceType::BodyDrive:          return static_cast<int>(G::Drive);
        case CurveSourceType::Spring:
        case CurveSourceType::SoftStop:
        case CurveSourceType::TensionCable:
        case CurveSourceType::FlexibleCable:
        case CurveSourceType::PulleyCable:
        case CurveSourceType::VectorForce:
        case CurveSourceType::ScalarForce:
        case CurveSourceType::ScalarTorque:
        case CurveSourceType::ThreePointForce:
        case CurveSourceType::ThreePointTorque:   return static_cast<int>(G::Force);
        case CurveSourceType::Contact:            return static_cast<int>(G::Contact);
        case CurveSourceType::Sensor:
        case CurveSourceType::Controller:         return static_cast<int>(G::SensorControl);
        case CurveSourceType::HydraulicCylinder:
        case CurveSourceType::HydraulicMotor:
        case CurveSourceType::HydraulicNode:
        case CurveSourceType::HydraulicComponent:
        case CurveSourceType::PowerSupply:
        case CurveSourceType::Inverter:
        case CurveSourceType::ElectricMotor:
        case CurveSourceType::EhaActuator:
        case CurveSourceType::EmaActuator:        return static_cast<int>(G::Mechatronics);
        case CurveSourceType::NativeChannel:
        default:                                  return kCustomChannelGroupCode;
        }
    }

    QJsonArray nativeChannels(int scenarioId)
    {
        QJsonArray out;
        if (!getCVM || !getCVM->getModelData() || scenarioId < 0)
            return out;
        const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
        const auto it = rec.solvedResults.find(scenarioId);
        if (it == rec.solvedResults.end() || !it->second)
            return out;
        auto motionModel = MxMotionExt::mxMotionModel(getCVM->getModelData());
        for (const auto& ch : it->second->channels) {
            QString srcName = rec.extDoc.entity(ch.sourceType, ch.sourceId).value("name").toString();
            if (srcName.isEmpty() && motionModel && ch.sourceType == QLatin1String("contacts")) {
                auto& mgr = motionModel->getManager<MechMotionData::mMotionContactManager>(Physical_MotionContact);
                if (auto* c = mgr.getData(ch.sourceId))
                    srcName = c->getName();
            }
            if (srcName.isEmpty())
                srcName = QStringLiteral("%1#%2").arg(ch.sourceType).arg(ch.sourceId);
            out.append(QJsonObject{
                {"sourceType", ch.sourceType},
                {"sourceId", ch.sourceId},
                {"sourceName", srcName},
                {"variable", ch.variable},
                {"label", friendlyNativeVariableLabel(ch.variable)},
                {"unit", ch.unit},
                {"components", ch.components}
            });
        }
        return out;
    }

    auto curveIdentity(const MechMotionData::mMotionCurveRequest& request, int scenarioId)
    {
        using namespace MechMotionData;
        const auto source=request.isNativeChannel()?request.m_nativeSource:mMotionCurveRequest::collectionForSource(request.m_sourceType);
        const auto variable=request.isNativeChannel()?request.m_nativeVariable:mMotionCurveRequest::nameForVariable(request.m_variable);
        int component=request.isNativeChannel()?request.m_nativeComponent:int(request.m_component);
        if(!request.isNativeChannel() && request.m_component==CurveComponent::Magnitude) {
            component=-1;
            for(const auto& value:nativeChannels(scenarioId)) {
                const auto channel=value.toObject();
                if(channel.value("sourceType").toString()==source && channel.value("sourceId").toInt(-1)==request.m_sourceId
                    && channel.value("variable").toString()==variable && channel.value("components").toInt()==1) { component=0;break; }
            }
        }
        return std::make_tuple(source,request.m_sourceId,variable,component);
    }
    const MechMotionData::mMotionCurveRequest* findRequest(
        const MechMotionData::mMotionScenario* scenario, int requestId)
    {
        if (!scenario) return nullptr;
        for (const auto& item : scenario->getCurveRequests()) {
            if (item.m_requestId == requestId)
                return &item;
        }
        return nullptr;
    }

    const MechMotionData::mMotionSensorBase* findSensor(int sensorId)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || sensorId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionSensorManager>(
            Physical_MotionSensor).getData(sensorId);
    }

    const MechMotionData::mMotionControllerBase* findController(int controllerId)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || controllerId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionControllerManager>(
            Physical_MotionController).getData(controllerId);
    }

    MechMainWindow::mMotionResultQueryService::ResultSeries queryRequest(
        const MechMotionData::mMotionScenario* scenario, const MechMotionData::mMotionCurveRequest& request)
    {
        using MechMainWindow::mMotionResultQueryService;
        if (!scenario || !scenario->hasResult())return {};
        if (mMotionResultQueryService::isVirtualStrainGaugeRequest(request)) {
            return mMotionResultQueryService::getFlexStrainGaugeSeries(
                scenario->getResult(),
                request,
                nullptr,
                getCVM ? getCVM->getModelData() : nullptr,
                scenario->getId());
        }
        if (request.isNativeChannel()) {
            if (!getCVM || !getCVM->getModelData())
                return {};
            const auto& rec = MxMotionExt::mxMotionRecord(getCVM->getModelData());
            const auto found = rec.solvedResults.find(scenario->getId());
            if (found == rec.solvedResults.end() || !found->second)
                return {};
            const auto& res = *found->second;
            for (const auto& ch : res.channels) {
                if (ch.sourceType != request.m_nativeSource || ch.sourceId != request.m_sourceId ||
                    ch.variable != request.m_nativeVariable)
                    continue;
                const int comps = ch.components;
                const std::size_t nFrames = res.frames.size();
                if (comps < 1 || nFrames == 0 || ch.values.size() != nFrames * std::size_t(comps))
                    return {};
                mMotionResultQueryService::ResultSeries series;
                series.times.reserve(static_cast<int>(nFrames));
                series.values.reserve(static_cast<int>(nFrames));
                for (std::size_t f = 0; f < nFrames; ++f) {
                    series.times.push_back(res.frames[f].seconds);
                    if (request.m_nativeComponent == -1) {
                        double sq = 0.0;
                        for (int c = 0; c < comps; ++c) {
                            const double v = ch.values[f * std::size_t(comps) + std::size_t(c)];
                            sq += v * v;
                        }
                        series.values.push_back(std::sqrt(sq));
                    } else if (request.m_nativeComponent >= 0 && request.m_nativeComponent < comps) {
                        series.values.push_back(ch.values[f * std::size_t(comps) + std::size_t(request.m_nativeComponent)]);
                    } else {
                        return {};
                    }
                }
                return series;
            }
            return {};
        }
        if (request.m_sourceType == MechMotionData::CurveSourceType::Sensor) {
            const auto* sensor = findSensor(request.m_sourceId);
            if (!sensor || !sensor->isEnabled())return {};
            return mMotionResultQueryService::getSensorSeries(scenario->getResult(), sensor, request.m_component);
        }
        if (request.m_sourceType == MechMotionData::CurveSourceType::Controller) {
            const auto* controller = findController(request.m_sourceId);
            if (!controller || !controller->isEnabled())return {};
            return mMotionResultQueryService::getControllerSeries(scenario->getResult(), request.m_sourceId, request.m_variable);
        }
        return mMotionResultQueryService::getResultSeries(scenario->getResult(), request);
    }

    void notifyCurveRequestChanged(int scenarioId)
    {
        emit MxMotionExt::MotionWorkbenchSignals::instance()->createUpdateMotionScenarioSig(false, scenarioId);
    }

    // 标量型传感器：曲线端只有一个"传感器值"，分量选择无意义
    bool sensorIsScalar(const MechMotionData::mMotionSensorBase* sensor)
    {
        if (!sensor)
            return true;
        switch (sensor->getType()) {
        case MechMotionData::SensorType::Distance:
        case MechMotionData::SensorType::Angle:
            return true;
        case MechMotionData::SensorType::DriveActuation: {
            const auto var = static_cast<const MechMotionData::mMotionDriveSensor*>(sensor)->getVariable();
            return var == MechMotionData::DriveSensorVariable::ImposedValue
                || var == MechMotionData::DriveSensorVariable::ImposedSpeed
                || var == MechMotionData::DriveSensorVariable::ImposedAcc;
        }
        default:
            return false;
        }
    }

    // 在序列中取最接近 t 的采样值（各曲线同源于求解帧，最近采样即精确匹配）
    double valueAtTime(const QVector<double>& times, const QVector<double>& values, double t)
    {
        const int count = qMin(times.size(), values.size());
        if (count == 0) return 0.0;
        const auto it = std::lower_bound(times.begin(), times.end(), t);
        if (it == times.begin()) return values[0];
        if (it == times.end()) return values[count - 1];
        const int hi = static_cast<int>(it - times.begin());
        const int lo = hi - 1;
        return (t - times[lo] <= times[hi] - t) ? values[lo] : values[hi];
    }
}

namespace MechMainWindow
{
    mMotionCurvePanel::mMotionCurvePanel(QWidget* parent)
        : mPanelBase(parent), m_scenarioId(-1)
    {
        setupUI();
        populateSourceTypeCombo();
        onSourceTypeChanged(m_comboSourceType->currentIndex());
    }

    mMotionCurvePanel::~mMotionCurvePanel()
    {
        if (m_mainLayout != nullptr)
        {
            delete m_mainLayout;
            m_mainLayout = nullptr;
        }
    }

    void mMotionCurvePanel::setupUI()
    {
        m_mainLayout = new QVBoxLayout(this);
        m_mainLayout->setContentsMargins(0, 0, 0, 0);
        m_mainLayout->setSpacing(MxFunctions::UiMetrics::rowGap());

        auto wrapNarrowRow = [this](QHBoxLayout* rowLayout) -> QWidget* {
            QWidget* host = new QWidget(this);
            host->setMinimumWidth(0);
            host->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            host->setLayout(rowLayout);
            return host;
        };

        // --- 1. 曲线配置 ---
        FoldSection* foldConfig = new FoldSection("曲线配置", this);

        m_comboSourceType = new QComboBox();
        MxMotionExt::makeComboCompactShrinkable(m_comboSourceType, 4);
        m_comboSourceType->setMaxVisibleItems(12);
        foldConfig->addRow(new PanelLabel("源类型:"), m_comboSourceType);

        m_comboObject = new QComboBox();
        MxMotionExt::makeComboCompactShrinkable(m_comboObject, 4);
        m_comboObject->setMaxVisibleItems(16);
        foldConfig->addRow(new PanelLabel("对象:"), m_comboObject);

        m_comboVarComp = new QComboBox();
        MxMotionExt::makeComboCompactShrinkable(m_comboVarComp, 4);
        m_comboVarComp->setMaxVisibleItems(16);
        foldConfig->addRow(new PanelLabel("变量分量:"), m_comboVarComp);

        m_editCurveName = new QLineEdit();
        m_editCurveName->setMinimumWidth(48);
        m_editCurveName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_editCurveName->setPlaceholderText("留空使用默认名称");
        foldConfig->addRow(new PanelLabel("曲线名称:"), m_editCurveName);

        m_btnAddCurve = new QPushButton("添加曲线");
        MxMotionExt::styleMotionPrimaryButton(m_btnAddCurve);
        m_btnClearCurves = new QPushButton("清空");
        MxMotionExt::styleMotionSecondaryButton(m_btnClearCurves);
        for (QPushButton* b : { m_btnClearCurves, m_btnAddCurve })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        QHBoxLayout* addRow = new QHBoxLayout();
        addRow->setContentsMargins(0, 0, 0, 0);
        addRow->setSpacing(MxFunctions::UiMetrics::rowGap());
        addRow->addWidget(m_btnClearCurves, 1);
        addRow->addWidget(m_btnAddCurve, 2);
        foldConfig->addRow(wrapNarrowRow(addRow));

        m_mainLayout->addWidget(foldConfig);

        // --- 1.5 虚拟应变片（柔性体动应力/动应变测点） ---
        m_foldVirtualGauge = new FoldSection("虚拟应变片测点", this);
        m_foldVirtualGauge->setObjectName(QStringLiteral("motionVirtualStrainGaugeSection"));

        m_comboGaugeBody = new QComboBox();
        m_comboGaugeBody->setObjectName(QStringLiteral("motionGaugeBodyCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeBody, 4);
        m_foldVirtualGauge->addRow(new PanelLabel("柔性体:"), m_comboGaugeBody);

        m_comboGaugeQty = new QComboBox();
        m_comboGaugeQty->setObjectName(QStringLiteral("motionGaugeQtyCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeQty, 4);
        for (MxMotionExt::FlexDynamicQuantity qty : MxMotionExt::allStressAndStrainQuantities())
        {
            const QString lbl = MxMotionExt::flexQuantityComboLabel(qty);
            const int idx = m_comboGaugeQty->count();
            m_comboGaugeQty->addItem(lbl, static_cast<int>(qty));
            m_comboGaugeQty->setItemData(idx, lbl, Qt::ToolTipRole);
        }
        m_foldVirtualGauge->addRow(new PanelLabel("物理分量:"), m_comboGaugeQty);

        m_comboGaugeMode = new QComboBox();
        m_comboGaugeMode->setObjectName(QStringLiteral("motionGaugeModeCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboGaugeMode, 4);
        m_comboGaugeMode->addItem(QStringLiteral("自动热点"), mMotionResultQueryService::kAutoPeakHotspotNode);
        m_comboGaugeMode->addItem(QStringLiteral("指定网格节点"), 0);
        m_foldVirtualGauge->addRow(new PanelLabel("测点模式:"), m_comboGaugeMode);

        m_spinGaugeNode = new QSpinBox();
        m_spinGaugeNode->setObjectName(QStringLiteral("motionGaugeNodeSpin"));
        m_spinGaugeNode->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spinGaugeNode->setRange(0, 999999);
        m_spinGaugeNode->setEnabled(false);
        m_spinGaugeNode->setToolTip(QStringLiteral("柔性体网格 0 基节点索引（自动热点模式下自动定位全场峰值危险节点）"));
        m_foldVirtualGauge->addRow(new PanelLabel("节点索引:"), m_spinGaugeNode);

        m_gaugePicker = new mPointPickerWidget(QStringLiteral("测点拾取"), QStringLiteral("拾取"), this);
        installSafePointPickerCalculator(m_gaugePicker);
        if (m_gaugePicker->pickController())
            m_gaugePicker->pickController()->setAllowedTypes(&MechCommon::pickGeoPointEdgeFaceSolidNodePart);
        for (auto* le : m_gaugePicker->findChildren<QLineEdit*>())
            le->setMinimumWidth(40);
        m_foldVirtualGauge->addRow(m_gaugePicker);

        m_lblGaugeSummary = new QLabel();
        m_lblGaugeSummary->setObjectName(QStringLiteral("motionGaugeSummaryLabel"));
        m_lblGaugeSummary->setWordWrap(false);
        m_lblGaugeSummary->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblGaugeSummary->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 11px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex()));
        m_lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
        m_foldVirtualGauge->addRow(m_lblGaugeSummary);

        m_btnJumpGaugePeak = new QPushButton(QStringLiteral("跳至峰值帧"));
        m_btnJumpGaugePeak->setObjectName(QStringLiteral("motionGaugeJumpPeakBtn"));
        MxMotionExt::styleMotionSecondaryButton(m_btnJumpGaugePeak);
        m_btnAddGaugeCurve = new QPushButton(QStringLiteral("添加测点"));
        m_btnAddGaugeCurve->setObjectName(QStringLiteral("motionGaugeAddCurveBtn"));
        MxMotionExt::styleMotionPrimaryButton(m_btnAddGaugeCurve);
        for (QPushButton* b : { m_btnJumpGaugePeak, m_btnAddGaugeCurve })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 6px; }"));
            b->setMinimumWidth(44);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        QHBoxLayout* gaugeBtnRow = new QHBoxLayout();
        gaugeBtnRow->setContentsMargins(0, 0, 0, 0);
        gaugeBtnRow->setSpacing(MxFunctions::UiMetrics::rowGap());
        gaugeBtnRow->addWidget(m_btnJumpGaugePeak, 1);
        gaugeBtnRow->addWidget(m_btnAddGaugeCurve, 1);
        m_foldVirtualGauge->addRow(wrapNarrowRow(gaugeBtnRow));

        m_foldVirtualGauge->hide();
        m_mainLayout->addWidget(m_foldVirtualGauge);

        // --- 2. 曲线列表 ---
        FoldSection* foldList = new FoldSection("曲线列表", this);
        m_listCurves = new QListWidget();
        m_listCurves->setProperty("mxSurface", true);
        m_listCurves->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_listCurves->setResizeMode(QListView::Adjust);
        m_listCurves->setSelectionMode(QAbstractItemView::NoSelection);
        m_listCurves->setMinimumWidth(80);
        m_listCurves->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        foldList->addRow(m_listCurves);
        m_mainLayout->addWidget(foldList);

        // --- 3. 显示设置 ---
        FoldSection* foldDisplay = new FoldSection("显示设置", this);

        m_comboXAxis = new QComboBox();
        m_comboXAxis->setObjectName(QStringLiteral("motionCurveXAxisCombo"));
        m_comboXAxis->addItem(QStringLiteral("时间 (s)"), -1);
        m_comboXAxis->setToolTip(QStringLiteral(
            "默认以时间为横轴；也可选择列表中的任意结果通道（如位移、压缩行程、变形量）作为横轴绘制载荷—行程 F-s 功量图等 X-Y 关系曲线"));
        MxMotionExt::makeComboCompactShrinkable(m_comboXAxis, 4);
        foldDisplay->addRow(new PanelLabel("横轴变量:"), m_comboXAxis);

        m_editTimeStart = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard);
        m_editTimeStart->setPlaceholderText("0");
        m_editTimeStart->setUnit(QStringLiteral("s"));
        foldDisplay->addRow(new PanelLabel("起始时间:"), m_editTimeStart);

        m_editTimeEnd = new MxFunctions::mCalcLineEdit(MxFunctions::mCalcLineEdit::CalcMode::Standard);
        m_editTimeEnd->setPlaceholderText("总时长");
        m_editTimeEnd->setUnit(QStringLiteral("s"));
        foldDisplay->addRow(new PanelLabel("结束时间:"), m_editTimeEnd);

        m_mainLayout->addWidget(foldDisplay);

        // --- 3.5 统计结果、频谱与试验对比 ---
        m_foldSignalAnalysis = new FoldSection("统计、频谱与试验对比", this);
        m_foldSignalAnalysis->setObjectName(QStringLiteral("motionSignalAnalysisSection"));

        m_tableCurveStats = new QTableWidget(0, 6, this);
        m_tableCurveStats->setObjectName(QStringLiteral("motionCurveStatsTable"));
        m_tableCurveStats->setHorizontalHeaderLabels({
            QStringLiteral("曲线"),
            QStringLiteral("最小"),
            QStringLiteral("最大"),
            QStringLiteral("均值"),
            QStringLiteral("RMS"),
            QStringLiteral("峰峰")
        });
        m_tableCurveStats->verticalHeader()->setVisible(false);
        m_tableCurveStats->setEditTriggers(QAbstractItemView::NoEditTriggers);
        m_tableCurveStats->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_tableCurveStats->setSelectionMode(QAbstractItemView::SingleSelection);
        m_tableCurveStats->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        m_tableCurveStats->horizontalHeader()->setStretchLastSection(true);
        m_tableCurveStats->setMinimumWidth(64);
        m_tableCurveStats->setMinimumHeight(76);
        m_tableCurveStats->setMaximumHeight(120);
        m_tableCurveStats->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_foldSignalAnalysis->addRow(m_tableCurveStats);

        m_comboSignalTarget = new QComboBox(this);
        m_comboSignalTarget->setObjectName(QStringLiteral("motionSignalTargetCombo"));
        MxMotionExt::makeComboCompactShrinkable(m_comboSignalTarget, 4);
        m_comboSignalTarget->setToolTip(QStringLiteral("选择开展 FFT 频谱与噪声评估或外部试验 CSV 对齐比较的目标可见曲线"));
        m_foldSignalAnalysis->addRow(new PanelLabel("目标曲线:"), m_comboSignalTarget);

        m_btnFftSpectrum = new QPushButton(QStringLiteral("FFT频谱"), this);
        m_btnFftSpectrum->setObjectName(QStringLiteral("motionCurveFftBtn"));
        m_btnRestoreTimePlot = new QPushButton(QStringLiteral("返回时域"), this);
        m_btnRestoreTimePlot->setObjectName(QStringLiteral("motionCurveRestoreTimeBtn"));
        m_btnImportTestCsv = new QPushButton(QStringLiteral("试验对比"), this);
        m_btnImportTestCsv->setObjectName(QStringLiteral("motionCurveTestCsvBtn"));
        m_btnAnalysisReport = new QPushButton(QStringLiteral("分析报告"), this);
        m_btnAnalysisReport->setObjectName(QStringLiteral("motionCurveReportBtn"));

        MxMotionExt::styleMotionPrimaryButton(m_btnFftSpectrum);
        MxMotionExt::styleMotionSecondaryButton(m_btnRestoreTimePlot);
        MxMotionExt::styleMotionSecondaryButton(m_btnImportTestCsv);
        MxMotionExt::styleMotionPrimaryButton(m_btnAnalysisReport);
        for (QPushButton* b : { m_btnFftSpectrum, m_btnRestoreTimePlot, m_btnImportTestCsv, m_btnAnalysisReport })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(42);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        m_btnFftSpectrum->setToolTip(QStringLiteral("对所选瞬态非线性曲线做等步长重采样、Hann 窗 FFT 频谱与振动噪声级 dB/dB(A) 评估"));
        m_btnRestoreTimePlot->setToolTip(QStringLiteral("从频谱视图或试验叠加视图恢复标准时域结果曲线"));
        m_btnImportTestCsv->setToolTip(QStringLiteral("导入外部试验 CSV/TXT 数据同屏叠绘，并计算 RMSE、峰值偏差与相关系数 R"));
        m_btnAnalysisReport->setToolTip(QStringLiteral("一键导出包含拓扑概况、曲线统计表、频谱噪声级与图表快照的 HTML / PDF 仿真分析报告"));

        QHBoxLayout* sigRow1 = new QHBoxLayout();
        sigRow1->setContentsMargins(0, 0, 0, 0);
        sigRow1->setSpacing(4);
        sigRow1->addWidget(m_btnFftSpectrum, 1);
        sigRow1->addWidget(m_btnRestoreTimePlot, 1);
        m_foldSignalAnalysis->addRow(wrapNarrowRow(sigRow1));

        QHBoxLayout* sigRow2 = new QHBoxLayout();
        sigRow2->setContentsMargins(0, 0, 0, 0);
        sigRow2->setSpacing(4);
        sigRow2->addWidget(m_btnImportTestCsv, 1);
        sigRow2->addWidget(m_btnAnalysisReport, 1);
        m_foldSignalAnalysis->addRow(wrapNarrowRow(sigRow2));

        m_lblSignalDiagnostics = new QLabel(QStringLiteral("添加可见曲线后自动刷新统计值；可一键做 FFT 频谱、试验 CSV 对齐及报告输出。"), this);
        m_lblSignalDiagnostics->setObjectName(QStringLiteral("motionSignalDiagnosticsLabel"));
        m_lblSignalDiagnostics->setWordWrap(true);
        m_lblSignalDiagnostics->setMinimumWidth(0);
        m_lblSignalDiagnostics->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        m_lblSignalDiagnostics->setStyleSheet(QStringLiteral(
            "QLabel { font-size: 11px; color: %1; background-color: %2; border: 1px solid %3; "
            "border-radius: 4px; padding: 4px 6px; }")
            .arg(MxFunctions::UiPalette::textHex(),
                 MxFunctions::UiPalette::panelHex(),
                 MxFunctions::UiPalette::borderHex()));
        m_foldSignalAnalysis->addRow(m_lblSignalDiagnostics);
        m_mainLayout->addWidget(m_foldSignalAnalysis);

        // --- 4. 导出设置 ---
        FoldSection* foldExport = new FoldSection("导出", this);
        m_spinExportInterval = new QSpinBox();
        m_spinExportInterval->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_spinExportInterval->setRange(0, 999999);
        m_spinExportInterval->setToolTip("0 表示全部导出；N 表示每隔 N 个点取一个");
        foldExport->addRow(new PanelLabel("抽样间隔:"), m_spinExportInterval);

        m_btnExportImage = new QPushButton(QStringLiteral("导出图片"));
        m_btnExportImage->setObjectName(QStringLiteral("motionExportCurveImageBtn"));
        m_btnExport = new QPushButton(QStringLiteral("导出数据"));
        m_btnExport->setObjectName(QStringLiteral("motionExportCurveCsvBtn"));
        MxMotionExt::styleMotionPrimaryButton(m_btnExportImage);
        MxMotionExt::styleMotionSecondaryButton(m_btnExport);
        for (QPushButton* b : { m_btnExportImage, m_btnExport })
        {
            b->setProperty("mxBtnNoTheme", true);
            b->setProperty("mxBtnNoMinCap", true);
            b->setStyleSheet(b->styleSheet() + QStringLiteral(" QPushButton { width: auto; min-width: 0px; padding: 0px 4px; }"));
            b->setMinimumWidth(46);
            b->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        }
        m_btnExportImage->setToolTip(QStringLiteral("将当前可见曲线导出为高清白底 PNG、无损矢量 SVG 或 PDF 报告插图"));
        m_btnExport->setToolTip(QStringLiteral("将当前可见曲线导出为 CSV 或 TXT 数据表"));
        QHBoxLayout* exportRow = new QHBoxLayout();
        exportRow->setContentsMargins(0, 0, 0, 0);
        exportRow->setSpacing(4);
        exportRow->addWidget(m_btnExportImage, 1);
        exportRow->addWidget(m_btnExport, 1);
        foldExport->addRow(wrapNarrowRow(exportRow));
        m_mainLayout->addWidget(foldExport);

        m_mainLayout->addStretch();

        // 信号只连接一次，保持始终连接
        connect(m_comboSourceType, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionCurvePanel::onSourceTypeChanged);
        connect(m_comboObject, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, &mMotionCurvePanel::onUIChanged);
        // 切换对象时，按所选对象实际子类型重建变量下拉（例如聚合大类下的弹簧/止挡/传感器/控制器/接触/虚拟应变片）
        connect(m_comboObject, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) {
            const auto oldNative=m_comboVarComp->currentData(nativeChannelRole).toJsonObject();
            const auto oldPair=m_comboVarComp->currentData().value<QPair<int,int>>();
            {
                const QSignalBlocker blockerVar(m_comboVarComp);
                populateVarCompCombo(getSelectedSourceTypeCode());
                for(int i=0;i<m_comboVarComp->count();++i) {
                    const auto candidate=m_comboVarComp->itemData(i,nativeChannelRole).toJsonObject();
                    if(!oldNative.isEmpty() ? candidate.value("variable")==oldNative.value("variable") && candidate.value("component")==oldNative.value("component")
                        : m_comboVarComp->itemData(i).value<QPair<int,int>>()==oldPair) { m_comboVarComp->setCurrentIndex(i);break; }
                }
            }
            if (!m_restoringRequest && !m_curveNameEditedByUser && m_editCurveName && !m_editCurveName->text().isEmpty()) {
                const QSignalBlocker blockerName(m_editCurveName);
                m_editCurveName->clear();
            }
            if (isVirtualGaugeUiSelected())
                refreshVirtualGaugeSection();
            onUIChanged();
        });
        connect(m_comboVarComp, QOverload<int>::of(&QComboBox::currentIndexChanged),
                this, [this](int) {
            if (!m_restoringRequest && !m_curveNameEditedByUser && m_editCurveName && !m_editCurveName->text().isEmpty()) {
                const QSignalBlocker blockerName(m_editCurveName);
                m_editCurveName->clear();
            }
            if (isVirtualGaugeUiSelected())
                refreshVirtualGaugeSection();
            onUIChanged();
        });
        connect(m_editCurveName, &QLineEdit::textEdited, this, [this](const QString& txt) {
            m_curveNameEditedByUser = !txt.trimmed().isEmpty();
        });
        connect(m_editCurveName, &QLineEdit::textChanged,
                this, &mMotionCurvePanel::onUIChanged);
        connect(m_btnAddCurve, &QPushButton::clicked, this, &mMotionCurvePanel::onAddCurve);
        connect(m_btnClearCurves, &QPushButton::clicked, this, &mMotionCurvePanel::onClearCurves);
        connect(m_btnExport, &QPushButton::clicked, this, &mMotionCurvePanel::onExportCurve);
        connect(m_btnExportImage, &QPushButton::clicked, this, &mMotionCurvePanel::onExportCurveImage);
        connect(m_btnFftSpectrum, &QPushButton::clicked, this, &mMotionCurvePanel::onPlotFftSpectrum);
        connect(m_btnRestoreTimePlot, &QPushButton::clicked, this, [this]() {
            refreshPlotCurves();
        });
        connect(m_btnImportTestCsv, &QPushButton::clicked, this, &mMotionCurvePanel::onImportTestCsvInteractive);
        connect(m_btnAnalysisReport, &QPushButton::clicked, this, &mMotionCurvePanel::onExportAnalysisReportInteractive);
        connect(m_comboXAxis, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (m_scenarioId < 0 || m_restoringRequest)
                return;
            if (getCVM && getCVM->getModelData()) {
                auto* md = getCVM->getModelData();
                auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
                MxMotionExt::setRecordExtensionFields(md, rec, QStringLiteral("scenarios"), m_scenarioId,
                                                      QJsonObject{{QStringLiteral("xAxisCurveRequestId"), xAxisCurveRequestId()}});
            }
            refreshPlotCurves();
        });
        connect(m_editTimeStart, &QLineEdit::editingFinished, this, &mMotionCurvePanel::onTimeRangeChanged);
        connect(m_editTimeEnd, &QLineEdit::editingFinished, this, &mMotionCurvePanel::onTimeRangeChanged);

        // 虚拟应变片交互连接
        connect(m_comboGaugeBody, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (isVirtualGaugeUiSelected() && m_comboGaugeBody->currentData().isValid()) {
                const int idx = findObjectIndex(kVirtualGaugeSourceUiCode, m_comboGaugeBody->currentData().toInt());
                if (idx >= 0 && idx != m_comboObject->currentIndex()) {
                    const QSignalBlocker blk(m_comboObject);
                    m_comboObject->setCurrentIndex(idx);
                }
            }
            refreshVirtualGaugeSection();
        });
        connect(m_comboGaugeQty, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            if (isVirtualGaugeUiSelected() && m_comboGaugeQty->currentIndex() >= 0
                && m_comboGaugeQty->currentIndex() < m_comboVarComp->count()) {
                const QSignalBlocker blk(m_comboVarComp);
                m_comboVarComp->setCurrentIndex(m_comboGaugeQty->currentIndex());
            }
            refreshVirtualGaugeSection();
        });
        connect(m_comboGaugeMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
            const bool manualNode = (m_comboGaugeMode->currentData().toInt() >= 0);
            m_spinGaugeNode->setEnabled(manualNode);
            refreshVirtualGaugeSection();
            if (isVirtualGaugeUiSelected())
                onUIChanged();
        });
        connect(m_spinGaugeNode, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int) {
            if (m_comboGaugeMode->currentData().toInt() >= 0) {
                refreshVirtualGaugeSection();
                if (isVirtualGaugeUiSelected())
                    onUIChanged();
            }
        });
        connect(m_gaugePicker, &mPointPickerWidget::coordinateChanged, this, [this]() {
            auto* scenario = getScenario();
            if (!scenario || !scenario->hasResult())
                return;
            const int bodyId = m_comboGaugeBody->currentData().isValid()
                ? m_comboGaugeBody->currentData().toInt()
                : getSelectedObjectId();
            const QVector3D picked = m_gaugePicker->coordinate();
            const int nearestNode = mMotionResultQueryService::findNearestFlexNode(
                scenario->getResult(), bodyId, picked, getCVM ? getCVM->getModelData() : nullptr, m_scenarioId);
            if (nearestNode >= 0) {
                {
                    const QSignalBlocker blkMode(m_comboGaugeMode);
                    const QSignalBlocker blkSpin(m_spinGaugeNode);
                    m_comboGaugeMode->setCurrentIndex(1); // 指定网格节点
                    m_spinGaugeNode->setEnabled(true);
                    m_spinGaugeNode->setValue(nearestNode);
                }
                refreshVirtualGaugeSection();
                if (isVirtualGaugeUiSelected())
                    onUIChanged();
            }
        });
        connect(m_btnAddGaugeCurve, &QPushButton::clicked, this, [this]() {
            if (m_comboGaugeBody->count() == 0)
                return;
            const int bodyId = m_comboGaugeBody->currentData().toInt();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            const auto qty = selectedVirtualGaugeQuantity();
            addVirtualStrainGaugeCurve(bodyId, nodeParam, qty);
        });
        connect(m_btnJumpGaugePeak, &QPushButton::clicked, this, [this]() {
            jumpToVirtualGaugePeakFrame();
        });
    }

    MechMotionData::mMotionScenario* mMotionCurvePanel::getScenario() const
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()) || m_scenarioId < 0)
            return nullptr;
        return MxMotionExt::mxMotionModel(getCVM->getModelData())->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(m_scenarioId);
    }

    void mMotionCurvePanel::newMotionCurvePanel()
    {
        setEditing(true);
        m_scenarioId = -1;

        const QSignalBlocker blockerSrc(m_comboSourceType);
        const QSignalBlocker blockerObj(m_comboObject);
        const QSignalBlocker blockerVar(m_comboVarComp);
        const QSignalBlocker blockerName(m_editCurveName);

        populateSourceTypeCombo();
        if (m_comboSourceType->count() > 0) {
            m_comboSourceType->setCurrentIndex(0);
            populateObjectCombo(static_cast<CurveSourceGroup>(m_comboSourceType->currentData().toInt()));
            populateVarCompCombo(getSelectedSourceTypeCode());
        } else {
            m_comboObject->clear();
            m_comboVarComp->clear();
        }
        m_editCurveName->clear();

        m_listCurves->clear();
        m_editTimeStart->clear();
        m_editTimeEnd->clear();
    }

    void mMotionCurvePanel::editMotionCurvePanel(int scenarioId)
    {
        setEditing(true);
        m_scenarioId = scenarioId;

        auto* scenario = getScenario();
        if (!scenario) return;

        // 默认时间范围为结果全程
        if (scenario->hasResult() && scenario->getResult()->getFrameCount() > 0) {
            const QSignalBlocker blockerStart(m_editTimeStart);
            const QSignalBlocker blockerEnd(m_editTimeEnd);
            m_editTimeStart->setText(QString::number(scenario->getResult()->m_frames.front().m_time, 'g', 12));
            m_editTimeEnd->setText(QString::number(scenario->getResult()->getTotalTime(), 'g', 12));
        }

        // 动态刷新当前模型/结果中存在的源大类（隐藏空大类，对齐商软体验）
        {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            populateSourceTypeCombo();
        }

        if (scenario->hasCurrentCurveRequest()) {
            applyRequestToUI(scenario->getCurrentCurveRequest());
        } else {
            const QSignalBlocker blockerObj(m_comboObject);
            const QSignalBlocker blockerVar(m_comboVarComp);
            onSourceTypeChanged(m_comboSourceType->currentIndex());
        }

        rebuildCurveList();
        if (m_comboXAxis && getCVM && getCVM->getModelData()) {
            auto* md = getCVM->getModelData();
            const auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
            const int savedXId = rec.extDoc.entity(QStringLiteral("scenarios"), m_scenarioId)
                                     .value(QStringLiteral("xAxisCurveRequestId")).toInt(-1);
            const int idx = m_comboXAxis->findData(savedXId);
            const QSignalBlocker blkX(m_comboXAxis);
            m_comboXAxis->setCurrentIndex(idx >= 0 ? idx : 0);
        }
        refreshVirtualGaugeSection();
        // 切换后自动显示该方案的曲线列表
        refreshPlotCurves();
    }

    void mMotionCurvePanel::uneditMotionCurvePanel()
    {
        if (!isEditing())
            return;
        setEditing(false);
        m_scenarioId = -1;
        m_listCurves->clear();
        clearVirtualGauge3dProbe();

        // 清空轴标题（曲线窗内容保留，动画面板打开时会按方案重新显示）
        auto* plotView = mCurveWindow::getInstance()->getPlotView();
        if (plotView) {
            PlotView::AxisSettings xAxis = plotView->getAxisSettings(PlotView::X_Bottom);
            xAxis.title = QStringLiteral("");
            plotView->setAxisSettings(PlotView::X_Bottom, xAxis);

            PlotView::AxisSettings yAxis = plotView->getAxisSettings(PlotView::Y_Left);
            yAxis.title = QStringLiteral("");
            plotView->setAxisSettings(PlotView::Y_Left, yAxis);
        }
    }

    void mMotionCurvePanel::updateUIFromData()
    {
        auto* scenario = getScenario();
        if (!scenario) return;

        {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            populateSourceTypeCombo();
        }

        if (scenario->hasCurrentCurveRequest()) {
            const QSignalBlocker blockerSrc(m_comboSourceType);
            const QSignalBlocker blockerObj(m_comboObject);
            const QSignalBlocker blockerVar(m_comboVarComp);
            const QSignalBlocker blockerName(m_editCurveName);
            applyRequestToUI(scenario->getCurrentCurveRequest());
        }
    }

    QVector<mMotionCurvePanel::SourceObjectEntry> mMotionCurvePanel::collectGroupEntries(CurveSourceGroup group) const
    {
        QVector<SourceObjectEntry> out;
        if (!getCVM || !getCVM->getModelData())
            return out;

        auto* rawModelData = getCVM->getModelData();
        auto modelData = MxMotionExt::mxMotionModel(rawModelData);
        const auto channels = nativeChannels(m_scenarioId);
        const auto& rec = MxMotionExt::mxMotionRecord(rawModelData);

        auto appendNativeType = [&](CurveSourceType type) {
            const QString collection = mMotionCurveRequest::collectionForSource(type);
            if (collection.isEmpty())
                return;
            const int code = static_cast<int>(type);
            const QString tag = subTypeTagForCode(code);
            QSet<int> added;
            for (const auto& value : channels) {
                const auto row = value.toObject();
                const int id = row.value("sourceId").toInt(-1);
                if (row.value("sourceType").toString() != collection || id < 0 || added.contains(id))
                    continue;
                QString name = row.value("sourceName").toString();
                if (name.isEmpty())
                    name = QString::number(id);
                out.push_back({code, id, name, tag});
                added.insert(id);
            }
            // 对于接触/力元等对象，若尚未求解或当前方案无通道但模型已启用定义，也允许提前浏览选择
            if (type == CurveSourceType::Contact) {
                if (modelData) {
                    auto& mgr = modelData->getManager<MechMotionData::mMotionContactManager>(Physical_MotionContact);
                    for (int id : mgr.getAllIDs()) {
                        if (added.contains(id))
                            continue;
                        if (auto* data = mgr.getData(id)) {
                            out.push_back({code, id, data->getName(), tag});
                            added.insert(id);
                        }
                    }
                }
                for (const auto& val : rec.extDoc.collection(QStringLiteral("contacts"))) {
                    const auto obj = val.toObject();
                    const int id = obj.value("id").toInt(-1);
                    if (id < 0 || added.contains(id) || !obj.value("enabled").toBool(true))
                        continue;
                    QString name = obj.value("name").toString().trimmed();
                    if (name.isEmpty())
                        name = QStringLiteral("接触_%1").arg(id);
                    out.push_back({code, id, name, tag});
                    added.insert(id);
                }
            }
        };

        switch (group) {
        case CurveSourceGroup::Body: {
            if (modelData) {
                auto& mgr = modelData->getManager<MechMotionData::mMotionBodyManager>(Physical_MotionBody);
                for (int id : mgr.getAllIDs()) {
                    if (auto* data = mgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Body), id, data->getName(), {}});
                }
            }
            break;
        }
        case CurveSourceGroup::Marker: {
            if (modelData) {
                auto& mgr = modelData->getManager<MechMotionData::mMotionMarkerManager>(Physical_MotionMarker);
                for (int id : mgr.getAllIDs()) {
                    if (auto* data = mgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Marker), id, data->getName(), {}});
                }
            }
            break;
        }
        case CurveSourceGroup::FlexBody: {
            appendNativeType(CurveSourceType::AutoFlexBody);
            appendNativeType(CurveSourceType::ImportedMnfBody);
            // 虚拟应变片（动应力/动应变测点）归并到柔性体大类下
            const auto* scenario = getScenario();
            QSet<int> addedGaugeBodies;
            const QString gaugeTag = subTypeTagForCode(kVirtualGaugeSourceUiCode);
            if (scenario && scenario->hasResult()) {
                for (const auto& fb : scenario->getResult()->m_flexBodies) {
                    if (addedGaugeBodies.contains(fb.m_bodyId))
                        continue;
                    QString label = fb.m_name.trimmed();
                    if (label.isEmpty())
                        label = QStringLiteral("柔性体_%1").arg(fb.m_bodyId);
                    out.push_back({kVirtualGaugeSourceUiCode, fb.m_bodyId, label, gaugeTag});
                    addedGaugeBodies.insert(fb.m_bodyId);
                }
            }
            if (addedGaugeBodies.isEmpty()) {
                for (const char* col : {"autoFlexBodies", "importedMnfBodies"}) {
                    for (const auto& val : rec.extDoc.collection(QLatin1String(col))) {
                        const auto obj = val.toObject();
                        const int bid = obj.value("targetBodyId").toInt(-1);
                        if (!obj.value("enabled").toBool(true) || bid < 0 || addedGaugeBodies.contains(bid))
                            continue;
                        QString label = obj.value("name").toString().trimmed();
                        if (label.isEmpty())
                            label = QStringLiteral("柔性体_%1").arg(bid);
                        out.push_back({kVirtualGaugeSourceUiCode, bid, label, gaugeTag});
                        addedGaugeBodies.insert(bid);
                    }
                }
            }
            break;
        }
        case CurveSourceGroup::Joint: {
            if (modelData) {
                auto& jointMgr = modelData->getManager<MechMotionData::mMotionJointManager>(Physical_MotionJoint);
                const QString jTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Joint));
                for (int id : jointMgr.getAllIDs()) {
                    if (auto* data = jointMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Joint), id, data->getName(), jTag});
                }
                auto& coupMgr = modelData->getManager<MechMotionData::mMotionCouplingManager>(Physical_MotionCoupling);
                const QString cTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Coupling));
                for (int id : coupMgr.getAllIDs()) {
                    if (auto* data = coupMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Coupling), id, data->getName(), cTag});
                }
            }
            break;
        }
        case CurveSourceGroup::Drive: {
            if (modelData) {
                auto& driveMgr = modelData->getManager<MechMotionData::mMotionDriveManager>(Physical_MotionDrive);
                const QString dTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Drive));
                for (int id : driveMgr.getAllIDs()) {
                    if (auto* data = driveMgr.getData(id))
                        out.push_back({static_cast<int>(CurveSourceType::Drive), id, data->getName(), dTag});
                }
            }
            appendNativeType(CurveSourceType::BodyDrive);
            break;
        }
        case CurveSourceGroup::Force: {
            for (CurveSourceType ft : {
                     CurveSourceType::Spring,
                     CurveSourceType::SoftStop,
                     CurveSourceType::TensionCable,
                     CurveSourceType::FlexibleCable,
                     CurveSourceType::PulleyCable,
                     CurveSourceType::VectorForce,
                     CurveSourceType::ScalarForce,
                     CurveSourceType::ScalarTorque,
                     CurveSourceType::ThreePointForce,
                     CurveSourceType::ThreePointTorque}) {
                appendNativeType(ft);
            }
            break;
        }
        case CurveSourceGroup::Contact: {
            appendNativeType(CurveSourceType::Contact);
            break;
        }
        case CurveSourceGroup::SensorControl: {
            if (modelData) {
                auto& sMgr = modelData->getManager<MechMotionData::mMotionSensorManager>(Physical_MotionSensor);
                const QString sTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Sensor));
                for (int id : sMgr.getAllIDs()) {
                    auto* data = sMgr.getData(id);
                    if (data && data->isEnabled())
                        out.push_back({static_cast<int>(CurveSourceType::Sensor), id, data->getName(), sTag});
                }
                auto& cMgr = modelData->getManager<MechMotionData::mMotionControllerManager>(Physical_MotionController);
                const QString cTag = subTypeTagForCode(static_cast<int>(CurveSourceType::Controller));
                for (int id : cMgr.getAllIDs()) {
                    auto* data = cMgr.getData(id);
                    if (data && data->isEnabled())
                        out.push_back({static_cast<int>(CurveSourceType::Controller), id, data->getName(), cTag});
                }
            }
            break;
        }
        case CurveSourceGroup::Mechatronics: {
            for (CurveSourceType mt : {
                     CurveSourceType::HydraulicCylinder,
                     CurveSourceType::HydraulicMotor,
                     CurveSourceType::HydraulicNode,
                     CurveSourceType::HydraulicComponent,
                     CurveSourceType::PowerSupply,
                     CurveSourceType::Inverter,
                     CurveSourceType::ElectricMotor,
                     CurveSourceType::EhaActuator,
                     CurveSourceType::EmaActuator}) {
                appendNativeType(mt);
            }
            break;
        }
        }
        return out;
    }

    void mMotionCurvePanel::populateSourceTypeCombo()
    {
        const int prevGroup = m_comboSourceType->currentData().isValid()
            ? m_comboSourceType->currentData().toInt()
            : -1;
        m_comboSourceType->clear();

        static const CurveSourceGroup kAllGroups[] = {
            CurveSourceGroup::Body,
            CurveSourceGroup::Marker,
            CurveSourceGroup::FlexBody,
            CurveSourceGroup::Joint,
            CurveSourceGroup::Drive,
            CurveSourceGroup::Force,
            CurveSourceGroup::Contact,
            CurveSourceGroup::SensorControl,
            CurveSourceGroup::Mechatronics
        };

        // 对标主流商软（ADAMS / RecurDyn / Ansys Motion）：仅展示当前模型或结果中实际存在对象的物理大类
        for (CurveSourceGroup group : kAllGroups) {
            if (!collectGroupEntries(group).isEmpty())
                m_comboSourceType->addItem(sourceGroupLabel(group), static_cast<int>(group));
        }

        // 空模型兜底，保留常用基础分类避免下拉框空白
        if (m_comboSourceType->count() == 0) {
            for (CurveSourceGroup fallback : {
                     CurveSourceGroup::Body,
                     CurveSourceGroup::Marker,
                     CurveSourceGroup::Joint,
                     CurveSourceGroup::Drive,
                     CurveSourceGroup::Contact,
                     CurveSourceGroup::SensorControl}) {
                m_comboSourceType->addItem(sourceGroupLabel(fallback), static_cast<int>(fallback));
            }
        }

        const int restoreIdx = m_comboSourceType->findData(prevGroup);
        if (restoreIdx >= 0)
            m_comboSourceType->setCurrentIndex(restoreIdx);
        else if (m_comboSourceType->count() > 0)
            m_comboSourceType->setCurrentIndex(0);
    }

    void mMotionCurvePanel::populateObjectCombo(CurveSourceGroup group)
    {
        m_comboObject->clear();
        const auto entries = collectGroupEntries(group);
        if (entries.isEmpty())
            return;

        QSet<int> distinctSubTypes;
        for (const auto& entry : entries)
            distinctSubTypes.insert(entry.sourceTypeCode);
        const bool showSubTypePrefix = (distinctSubTypes.size() > 1);

        for (const auto& entry : entries) {
            const QString display = (showSubTypePrefix && !entry.subTypeTag.isEmpty())
                ? QStringLiteral("[%1] %2").arg(entry.subTypeTag, entry.rawName)
                : entry.rawName;
            m_comboObject->addItem(display, entry.objectId);
            const int idx = m_comboObject->count() - 1;
            m_comboObject->setItemData(idx, entry.sourceTypeCode, objectSourceTypeRole);
            m_comboObject->setItemData(idx, entry.rawName, objectRawNameRole);
            m_comboObject->setItemData(idx, display, Qt::ToolTipRole);
        }
    }

    void mMotionCurvePanel::populateVarCompCombo(int sourceTypeCode)
    {
        m_comboVarComp->clear();

        if (sourceTypeCode == kVirtualGaugeSourceUiCode) {
            const int bodyId = getSelectedObjectId();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            for (MxMotionExt::FlexDynamicQuantity qty : MxMotionExt::allStressAndStrainQuantities()) {
                const QString label = MxMotionExt::flexQuantityComboLabel(qty);
                const QPair<int, int> pair{static_cast<int>(MechMotionData::CurveVariable::NativeChannel),
                                           static_cast<int>(MechMotionData::CurveComponent::Magnitude)};
                m_comboVarComp->addItem(label, QVariant::fromValue(pair));
                const int idx = m_comboVarComp->count() - 1;
                QJsonObject meta{
                    {"sourceType", QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource)},
                    {"sourceId", bodyId},
                    {"variable", MxMotionExt::flexQuantityKey(qty)},
                    {"component", nodeParam},
                    {"displayLabel", label},
                    {"unit", MxMotionExt::flexQuantityUnit(qty)},
                    {"legacyItem", false}
                };
                m_comboVarComp->setItemData(idx, meta, nativeChannelRole);
                m_comboVarComp->setItemData(idx, label, Qt::ToolTipRole);
            }
            return;
        }

        const auto type = static_cast<MechMotionData::CurveSourceType>(sourceTypeCode);

        auto addVC = [this](MechMotionData::CurveVariable var, MechMotionData::CurveComponent comp, const QString& label) {
            QPair<int, int> pair(static_cast<int>(var), static_cast<int>(comp));
            m_comboVarComp->addItem(label, QVariant::fromValue(pair));
        };

        auto addVecVars = [&](const QString& base, MechMotionData::CurveVariable var) {
            addVC(var, MechMotionData::CurveComponent::X, base + " X");
            addVC(var, MechMotionData::CurveComponent::Y, base + " Y");
            addVC(var, MechMotionData::CurveComponent::Z, base + " Z");
            addVC(var, MechMotionData::CurveComponent::Magnitude, base + " 幅值");
        };

        auto addNativeVecVars = [&](const QString& base, const QString& sourceCol, const QString& varName, const QString& unit) {
            const int objId = getSelectedObjectId();
            static const char* kSuffixes[] = {" X", " Y", " Z", " 幅值"};
            static const int kNativeComps[] = {0, 1, 2, -1};
            static const MechMotionData::CurveComponent kComps[] = {
                MechMotionData::CurveComponent::X,
                MechMotionData::CurveComponent::Y,
                MechMotionData::CurveComponent::Z,
                MechMotionData::CurveComponent::Magnitude
            };
            for (int k = 0; k < 4; ++k) {
                const QString fullLabel = unit.isEmpty()
                    ? (base + QString::fromUtf8(kSuffixes[k]))
                    : QStringLiteral("%1%2 (%3)").arg(base, QString::fromUtf8(kSuffixes[k]), unit);
                const QPair<int, int> pair(static_cast<int>(MechMotionData::CurveVariable::NativeChannel),
                                           static_cast<int>(kComps[k]));
                m_comboVarComp->addItem(fullLabel, QVariant::fromValue(pair));
                const int idx = m_comboVarComp->count() - 1;
                QJsonObject meta{
                    {"sourceType", sourceCol},
                    {"sourceId", objId},
                    {"variable", varName},
                    {"label", base},
                    {"components", 3},
                    {"component", kNativeComps[k]},
                    {"displayLabel", fullLabel},
                    {"unit", unit},
                    {"legacyItem", false}
                };
                m_comboVarComp->setItemData(idx, meta, nativeChannelRole);
                m_comboVarComp->setItemData(idx, fullLabel, Qt::ToolTipRole);
            }
        };

        switch (type) {
        case MechMotionData::CurveSourceType::Marker:
            addVecVars("位置", MechMotionData::CurveVariable::Position);
            addVecVars("速度", MechMotionData::CurveVariable::Velocity);
            addVecVars("加速度", MechMotionData::CurveVariable::Acceleration);
            addVecVars("角度", MechMotionData::CurveVariable::Rotation);
            addVecVars("角速度", MechMotionData::CurveVariable::AngularVelocity);
            addVecVars("角加速度", MechMotionData::CurveVariable::AngularAcceleration);
            break;

        case MechMotionData::CurveSourceType::Body:
            addVecVars("位置", MechMotionData::CurveVariable::Position);
            addVecVars("速度", MechMotionData::CurveVariable::Velocity);
            addVecVars("加速度", MechMotionData::CurveVariable::Acceleration);
            addVecVars("角度", MechMotionData::CurveVariable::Rotation);
            addVecVars("角速度", MechMotionData::CurveVariable::AngularVelocity);
            addVecVars("角加速度", MechMotionData::CurveVariable::AngularAcceleration);
            addVecVars("位移增量", MechMotionData::CurveVariable::Displacement);
            addVC(MechMotionData::CurveVariable::PotentialEnergy, MechMotionData::CurveComponent::Magnitude, "势能");
            addVC(MechMotionData::CurveVariable::KineticEnergy, MechMotionData::CurveComponent::Magnitude, "动能");
            break;

        case MechMotionData::CurveSourceType::Joint:
            addVecVars("节点I 位置", MechMotionData::CurveVariable::Position);
            addVecVars("节点I 速度", MechMotionData::CurveVariable::Velocity);
            addVecVars("节点I 加速度", MechMotionData::CurveVariable::Acceleration);
            addVecVars("节点I 角度", MechMotionData::CurveVariable::Rotation);
            addVecVars("节点I 角速度", MechMotionData::CurveVariable::AngularVelocity);
            addVecVars("节点I 角加速度", MechMotionData::CurveVariable::AngularAcceleration);
            addVecVars("全局系基本体反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("全局系基本体反力矩", MechMotionData::CurveVariable::ReactionTorque);
            addNativeVecVars(QStringLiteral("副参考系动作体反力"), QStringLiteral("joints"), QStringLiteral("JointReactionForce"), QStringLiteral("N"));
            addNativeVecVars(QStringLiteral("副参考系动作体反力矩"), QStringLiteral("joints"), QStringLiteral("JointReactionTorque"), QStringLiteral("N·mm"));
            break;

        case MechMotionData::CurveSourceType::Coupling:
            addVecVars("节点I 位置", MechMotionData::CurveVariable::Position);
            addVecVars("节点I 速度", MechMotionData::CurveVariable::Velocity);
            addVecVars("节点I 加速度", MechMotionData::CurveVariable::Acceleration);
            addVecVars("节点I 角度", MechMotionData::CurveVariable::Rotation);
            addVecVars("节点I 角速度", MechMotionData::CurveVariable::AngularVelocity);
            addVecVars("节点I 角加速度", MechMotionData::CurveVariable::AngularAcceleration);
            addVecVars("全局系基本体反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("全局系基本体反力矩", MechMotionData::CurveVariable::ReactionTorque);
            break;

        case MechMotionData::CurveSourceType::Drive:
            addVecVars("绝对位置", MechMotionData::CurveVariable::Position);
            addVecVars("绝对速度", MechMotionData::CurveVariable::Velocity);
            addVecVars("绝对加速度", MechMotionData::CurveVariable::Acceleration);
            addVecVars("绝对角度", MechMotionData::CurveVariable::Rotation);
            addVC(MechMotionData::CurveVariable::ImposedValue, MechMotionData::CurveComponent::Magnitude, "驱动位移");
            addVC(MechMotionData::CurveVariable::ImposedSpeed, MechMotionData::CurveComponent::Magnitude, "驱动速度");
            addVC(MechMotionData::CurveVariable::ImposedAcc, MechMotionData::CurveComponent::Magnitude, "驱动加速度");
            addVecVars("驱动力", MechMotionData::CurveVariable::ActuationForce);
            addVecVars("驱动力矩", MechMotionData::CurveVariable::ActuationTorque);
            addVecVars("约束反力", MechMotionData::CurveVariable::ReactionForce);
            addVecVars("约束反力矩", MechMotionData::CurveVariable::ReactionTorque);
            break;

        case MechMotionData::CurveSourceType::Sensor: {
            // 按当前所选传感器实例区分输出形态：标量型仅"传感器值"，矢量型提供分量
            if (sensorIsScalar(findSensor(m_comboObject->currentData().toInt()))) {
                addVC(MechMotionData::CurveVariable::SensorValue,
                    MechMotionData::CurveComponent::Magnitude, "传感器值");
            }
            else {
                addVC(MechMotionData::CurveVariable::SensorValue, MechMotionData::CurveComponent::X, "传感器值 X");
                addVC(MechMotionData::CurveVariable::SensorValue, MechMotionData::CurveComponent::Y, "传感器值 Y");
                addVC(MechMotionData::CurveVariable::SensorValue, MechMotionData::CurveComponent::Z, "传感器值 Z");
                addVC(MechMotionData::CurveVariable::SensorValue, MechMotionData::CurveComponent::Magnitude, "传感器值 幅值");
            }
            break;
        }
        case MechMotionData::CurveSourceType::Controller: {
            // PID 历史为标量序列：目标值/反馈值/误差/输出
            addVC(MechMotionData::CurveVariable::PidTarget,   MechMotionData::CurveComponent::Magnitude, "目标值");
            addVC(MechMotionData::CurveVariable::PidFeedback, MechMotionData::CurveComponent::Magnitude, "反馈值");
            addVC(MechMotionData::CurveVariable::PidError,    MechMotionData::CurveComponent::Magnitude, "误差");
            addVC(MechMotionData::CurveVariable::PidOutput,   MechMotionData::CurveComponent::Magnitude, "输出");
            break;
        }
        default: break;
        }
        const auto collection=mMotionCurveRequest::collectionForSource(type);
        const int objectId=getSelectedObjectId();QSet<QString> added;
        for (int i = 0; i < m_comboVarComp->count(); ++i) {
            const auto preMeta = m_comboVarComp->itemData(i, nativeChannelRole).toJsonObject();
            if (!preMeta.isEmpty())
                added.insert(preMeta.value("variable").toString() + QLatin1Char('/') + QString::number(preMeta.value("component").toInt()));
        }
        for(const auto& value:nativeChannels(m_scenarioId)) {
            const auto channel=value.toObject();
            if(channel.value("sourceType").toString()!=collection || channel.value("sourceId").toInt(-1)!=objectId)continue;
            const QString variable=channel.value("variable").toString();
            const int components=channel.value("components").toInt();
            if(variable.isEmpty() || components<1 || components>1024)continue;
            const auto var=mMotionCurveRequest::variableFromName(variable);
            const bool euler=variable=="Rotation" || variable=="RotationJ";
            const int count=components+(components==3&&!euler?1:0);
            for(int c=0;c<count;++c) {
                const int nativeComponent=c==components?-1:c;
                const QString key=variable+QLatin1Char('/')+QString::number(nativeComponent);
                if(added.contains(key))continue;added.insert(key);
                const auto comp=components==1||nativeComponent==-1?CurveComponent::Magnitude:static_cast<CurveComponent>(c);
                const QPair<int,int> pair{int(var),int(comp)};int existing=-1;
                if(var!=CurveVariable::NativeChannel)for(int i=0;i<m_comboVarComp->count();++i)
                    if(m_comboVarComp->itemData(i).value<QPair<int,int>>()==pair
                        && m_comboVarComp->itemData(i,nativeChannelRole).isNull()) { existing=i;break; }
                QString label=channel.value("label").toString(variable);
                if(nativeComponent==-1)label+=tr(" 幅值");
                else if(components==3)label+=QLatin1Char(' ')+QString(QChar('X'+c));
                else if(components>1)label+=tr(" 分量 %1").arg(c+1);
                const auto unit=channel.value("unit").toString();
                if(!unit.isEmpty())label+=QStringLiteral(" (%1)").arg(unit);
                const bool legacyItem=existing>=0;
                if(existing<0) { m_comboVarComp->addItem(label,QVariant::fromValue(pair));existing=m_comboVarComp->count()-1; }
                auto metadata=channel;metadata["component"]=nativeComponent;metadata["displayLabel"]=label;
                metadata["legacyItem"]=legacyItem;
                m_comboVarComp->setItemData(existing,metadata,nativeChannelRole);
                m_comboVarComp->setItemData(existing,label,Qt::ToolTipRole);
            }
        }
    }

    void mMotionCurvePanel::onSourceTypeChanged(int index)
    {
        if (index < 0) return;
        const int groupCode = m_comboSourceType->currentData().toInt();
        {
            const QSignalBlocker blockerObj(m_comboObject);
            const QSignalBlocker blockerVar(m_comboVarComp);
            if (groupCode == kCustomChannelGroupCode) {
                m_comboObject->clear();
                m_comboVarComp->clear();
            } else {
                populateObjectCombo(static_cast<CurveSourceGroup>(groupCode));
                populateVarCompCombo(getSelectedSourceTypeCode());
            }
        }
        if (!m_restoringRequest && !m_curveNameEditedByUser && m_editCurveName && !m_editCurveName->text().isEmpty()) {
            const QSignalBlocker blockerName(m_editCurveName);
            m_editCurveName->clear();
        }
        refreshVirtualGaugeSection();
        onUIChanged();
    }

    int mMotionCurvePanel::getSelectedSourceTypeCode() const
    {
        if (m_comboObject && m_comboObject->currentIndex() >= 0) {
            const QVariant v = m_comboObject->currentData(objectSourceTypeRole);
            if (v.isValid())
                return v.toInt();
        }
        const int groupCode = m_comboSourceType ? m_comboSourceType->currentData().toInt() : 0;
        switch (static_cast<CurveSourceGroup>(groupCode)) {
        case CurveSourceGroup::Body:          return static_cast<int>(CurveSourceType::Body);
        case CurveSourceGroup::Marker:        return static_cast<int>(CurveSourceType::Marker);
        case CurveSourceGroup::FlexBody:      return static_cast<int>(CurveSourceType::AutoFlexBody);
        case CurveSourceGroup::Joint:         return static_cast<int>(CurveSourceType::Joint);
        case CurveSourceGroup::Drive:         return static_cast<int>(CurveSourceType::Drive);
        case CurveSourceGroup::Force:         return static_cast<int>(CurveSourceType::Spring);
        case CurveSourceGroup::Contact:       return static_cast<int>(CurveSourceType::Contact);
        case CurveSourceGroup::SensorControl: return static_cast<int>(CurveSourceType::Sensor);
        case CurveSourceGroup::Mechatronics:  return static_cast<int>(CurveSourceType::HydraulicCylinder);
        }
        return static_cast<int>(CurveSourceType::NativeChannel);
    }

    int mMotionCurvePanel::getSelectedObjectId() const
    {
        return m_comboObject && m_comboObject->currentData().isValid()
            ? m_comboObject->currentData().toInt()
            : -1;
    }

    QString mMotionCurvePanel::getSelectedObjectName() const
    {
        if (!m_comboObject || m_comboObject->currentIndex() < 0)
            return {};
        const QString raw = m_comboObject->currentData(objectRawNameRole).toString();
        return raw.isEmpty() ? m_comboObject->currentText() : raw;
    }

    int mMotionCurvePanel::findObjectIndex(int sourceTypeCode, int objectId) const
    {
        if (!m_comboObject)
            return -1;
        for (int i = 0; i < m_comboObject->count(); ++i) {
            if (m_comboObject->itemData(i, objectSourceTypeRole).toInt() == sourceTypeCode
                && m_comboObject->itemData(i).toInt() == objectId) {
                return i;
            }
        }
        return -1;
    }

    mMotionCurvePanel::VarCompItem mMotionCurvePanel::getSelectedVarComp() const
    {
        QPair<int, int> pair = m_comboVarComp->currentData().value<QPair<int, int>>();
        VarCompItem vc;
        vc.variable = static_cast<MechMotionData::CurveVariable>(pair.first);
        vc.component = static_cast<MechMotionData::CurveComponent>(pair.second);
        vc.label = m_comboVarComp->currentText();
        vc.nativeChannel = m_comboVarComp->currentData(nativeChannelRole).toJsonObject();
        return vc;
    }

    QString mMotionCurvePanel::requestTitle(const MechMotionData::mMotionCurveRequest& req)
    {
        return req.m_requestName.isEmpty() ? req.getFullLabel() : req.m_requestName;
    }

    QString mMotionCurvePanel::uniqueCurveTitle(const QString& base) const
    {
        auto* scenario = getScenario();
        if (!scenario) return base;

        auto titleUsed = [scenario](const QString& title) {
            for (const auto& item : scenario->getCurveRequests()) {
                if (requestTitle(item) == title)
                    return true;
            }
            return false;
        };

        QString title = base;
        int suffix = 2;
        while (titleUsed(title)) {
            title = QString("%1 (%2)").arg(base).arg(suffix);
            ++suffix;
        }
        return title;
    }

    QColor mMotionCurvePanel::autoColorFor(int index)
    {
        const auto& palette = PlotView::PlotColor;
        if (palette.isEmpty())
            return QColor(Qt::red);
        return palette.value(index % palette.size());
    }

    void mMotionCurvePanel::rebuildCurveList()
    {
        m_listCurves->clear();

        auto* scenario = getScenario();
        if (!scenario) {
            refreshXAxisCombo();
            return;
        }

        const auto& requests = scenario->getCurveRequests();
        for (int i = 0; i < static_cast<int>(requests.size()); ++i) {
            auto* item = new QListWidgetItem(m_listCurves);
            item->setData(Qt::UserRole, requests[i].m_requestId);
            QWidget* row = createCurveRowWidget(requests[i], i);
            item->setSizeHint(row->sizeHint());
            m_listCurves->addItem(item);
            m_listCurves->setItemWidget(item, row);
        }
        refreshXAxisCombo();
    }

    void mMotionCurvePanel::refreshXAxisCombo()
    {
        if (!m_comboXAxis)
            return;
        const int prevReqId = m_comboXAxis->currentData().isValid() ? m_comboXAxis->currentData().toInt() : -1;
        const QSignalBlocker blk(m_comboXAxis);
        m_comboXAxis->clear();
        m_comboXAxis->addItem(QStringLiteral("时间 (s)"), -1);

        if (auto* scenario = getScenario()) {
            for (const auto& req : scenario->getCurveRequests()) {
                m_comboXAxis->addItem(requestTitle(req), req.m_requestId);
            }
        }
        const int idx = m_comboXAxis->findData(prevReqId);
        m_comboXAxis->setCurrentIndex(idx >= 0 ? idx : 0);
    }

    int mMotionCurvePanel::xAxisCurveRequestId() const
    {
        if (!m_comboXAxis || !m_comboXAxis->currentData().isValid())
            return -1;
        return m_comboXAxis->currentData().toInt();
    }

    bool mMotionCurvePanel::setXAxisCurveRequestId(int requestId)
    {
        if (!m_comboXAxis)
            return false;
        refreshXAxisCombo();
        const int idx = m_comboXAxis->findData(requestId);
        if (idx < 0)
            return false;
        m_comboXAxis->setCurrentIndex(idx);
        refreshPlotCurves();
        return true;
    }

    QWidget* mMotionCurvePanel::createCurveRowWidget(const MechMotionData::mMotionCurveRequest& req, int rowIndex)
    {
        QWidget* row = new QWidget(m_listCurves);
        QHBoxLayout* layout = new QHBoxLayout(row);
        layout->setContentsMargins(4, 2, 4, 2);
        layout->setSpacing(6);

        const int requestId = req.m_requestId;
        const QColor initColor = req.m_color.isValid() ? req.m_color : autoColorFor(rowIndex);

        // 色块按钮：打开取色对话框
        QPushButton* colorBtn = new QPushButton(row);
        colorBtn->setFixedSize(20, 20);
        auto styleColorBtn = [colorBtn](const QColor& c) {
            colorBtn->setProperty("mxBtnNoTheme", true);
            colorBtn->setStyleSheet(QStringLiteral("QPushButton { background-color: %1; border: 1px solid %2; border-radius: 2px; }")
                .arg(c.name(), MxFunctions::UiPalette::borderHex()));
        };
        styleColorBtn(initColor);
        connect(colorBtn, &QPushButton::clicked, this, [this, requestId, styleColorBtn]() {
            auto* scenario = getScenario();
            const MechMotionData::mMotionCurveRequest* cur = findRequest(scenario, requestId);
            if (!scenario || !cur) return;

            const QColor picked = QColorDialog::getColor(
                cur->m_color.isValid() ? cur->m_color : QColor(Qt::white), this, tr("选择曲线颜色"));
            if (!picked.isValid()) return;

            MechMotionData::mMotionCurveRequest updated = *cur;
            updated.m_color = picked;
            scenario->updateCurveRequest(updated);
            styleColorBtn(picked);
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        // 曲线名称
        auto* nameLabel = new CurveNameLabel(requestTitle(req), row);
        const auto* scenario = getScenario();
        if (scenario && scenario->hasResult() && !queryRequest(scenario, req).isValid()) {
            nameLabel->setText(requestTitle(req) + tr("（结果不可用）"));
            nameLabel->setToolTip(requestTitle(req) + tr("\n结果不可用：目标未参与本次求解，或所需通道缺失、采样/单位不匹配。不会以零值代替。"));
            row->setProperty("mxResultAvailable", false);
        } else {
            row->setProperty("mxResultAvailable", true);
        }

        // 可见性
        QCheckBox* visibleChk = new QCheckBox("显示", row);
        visibleChk->setChecked(req.m_visible);
        connect(visibleChk, &QCheckBox::toggled, this, [this, requestId](bool visible) {
            auto* scenario = getScenario();
            const MechMotionData::mMotionCurveRequest* cur = findRequest(scenario, requestId);
            if (!scenario || !cur) return;

            MechMotionData::mMotionCurveRequest updated = *cur;
            updated.m_visible = visible;
            scenario->updateCurveRequest(updated);
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        // 删除
        QPushButton* removeBtn = new QPushButton("删除", row);
        removeBtn->setFlat(true);
        connect(removeBtn, &QPushButton::clicked, this, [this, requestId]() {
            auto* scenario = getScenario();
            if (!scenario) return;
            scenario->removeCurveRequest(requestId);
            rebuildCurveList();
            refreshPlotCurves();
            notifyCurveRequestChanged(m_scenarioId);
        });

        layout->addWidget(colorBtn);
        layout->addWidget(nameLabel, 1);
        layout->addWidget(visibleChk);
        layout->addWidget(removeBtn);
        return row;
    }

    bool mMotionCurvePanel::timeWindow(double& start, double& end) const
    {
        double s = 0.0, e = 0.0;
        const bool startOk = MxMotionExt::evalMotionCalcText(m_editTimeStart->text(), s);
        const bool endOk = MxMotionExt::evalMotionCalcText(m_editTimeEnd->text(), e);
        if (!startOk && !endOk)
            return false;
        start = startOk ? s : 0.0;
        end = endOk ? e : std::numeric_limits<double>::infinity();
        return true;
    }

    mMotionCurvePanel::VisibleSeries mMotionCurvePanel::collectSeries(
        const MechMotionData::mMotionScenario* scenario)
    {
        VisibleSeries out;
        if (!scenario || !scenario->hasResult())
            return out;

        int colorIndex = 0;
        for (const auto& req : scenario->getCurveRequests()) {
            if (!req.m_visible)
                continue;

            const auto series = queryRequest(scenario, req);
            if (!series.isValid())
                continue;

            QVector<double> times, values;
            times.reserve(series.times.size());
            values.reserve(series.values.size());
            for (int i = 0; i < qMin(series.times.size(), series.values.size()); ++i) {
                times.push_back(series.times[i]);
                values.push_back(series.values[i]);
            }
            if (times.isEmpty())
                continue;

            out.xs.push_back(times);
            out.ys.push_back(values);
            out.titles.push_back(requestTitle(req));
            out.colors.push_back(req.m_color.isValid() ? req.m_color : autoColorFor(colorIndex));
            ++colorIndex;
        }
        return out;
    }

    mMotionCurvePanel::VisibleSeries mMotionCurvePanel::collectVisibleSeries() const
    {
        const auto* scenario = getScenario();
        const int xReqId = xAxisCurveRequestId();
        if (scenario && scenario->hasResult() && xReqId >= 0) {
            if (const auto* xReq = findRequest(scenario, xReqId)) {
                const auto xRaw = queryRequest(scenario, *xReq);
                if (xRaw.isValid()) {
                    QVector<double> xTimes, xValues;
                    const int nX = qMin(xRaw.times.size(), xRaw.values.size());
                    xTimes.reserve(nX);
                    xValues.reserve(nX);
                    for (int i = 0; i < nX; ++i) {
                        xTimes.push_back(xRaw.times[i]);
                        xValues.push_back(xRaw.values[i]);
                    }

                    double start = 0.0, end = 0.0;
                    const bool hasWin = timeWindow(start, end);

                    int otherVisibleCount = 0;
                    for (const auto& req : scenario->getCurveRequests()) {
                        if (req.m_visible && req.m_requestId != xReqId && queryRequest(scenario, req).isValid())
                            ++otherVisibleCount;
                    }

                    VisibleSeries xyOut;
                    xyOut.xAxisTitle = requestTitle(*xReq);
                    xyOut.isXYMode = true;

                    int colorIndex = 0;
                    for (const auto& req : scenario->getCurveRequests()) {
                        if (!req.m_visible) {
                            continue;
                        }
                        const QColor col = req.m_color.isValid() ? req.m_color : autoColorFor(colorIndex);
                        ++colorIndex;
                        if (otherVisibleCount > 0 && req.m_requestId == xReqId)
                            continue;

                        const auto yRaw = queryRequest(scenario, req);
                        if (!yRaw.isValid())
                            continue;

                        const int nY = qMin(yRaw.times.size(), yRaw.values.size());
                        QVector<double> xs, ys;
                        xs.reserve(nY);
                        ys.reserve(nY);
                        for (int i = 0; i < nY; ++i) {
                            const double t = yRaw.times[i];
                            if (hasWin && (t < start || t > end))
                                continue;
                            xs.push_back(valueAtTime(xTimes, xValues, t));
                            ys.push_back(yRaw.values[i]);
                        }
                        if (xs.isEmpty())
                            continue;

                        xyOut.xs.push_back(xs);
                        xyOut.ys.push_back(ys);
                        xyOut.titles.push_back(requestTitle(req));
                        xyOut.colors.push_back(col);
                    }
                    return xyOut;
                }
            }
        }

        VisibleSeries out = collectSeries(scenario);
        if (!out.isValid())
            return out;

        double start = 0.0, end = 0.0;
        if (!timeWindow(start, end))
            return out;

        // 时间范围过滤
        VisibleSeries filtered;
        filtered.xAxisTitle = out.xAxisTitle;
        filtered.isXYMode = false;
        for (int c = 0; c < out.xs.size(); ++c) {
            QVector<double> times, values;
            for (int i = 0; i < out.xs[c].size(); ++i) {
                if (out.xs[c][i] < start || out.xs[c][i] > end)
                    continue;
                times.push_back(out.xs[c][i]);
                values.push_back(out.ys[c][i]);
            }
            if (times.isEmpty())
                continue;

            filtered.xs.push_back(times);
            filtered.ys.push_back(values);
            filtered.titles.push_back(out.titles[c]);
            filtered.colors.push_back(out.colors[c]);
        }
        return filtered;
    }

    bool mMotionCurvePanel::applySeriesToPlot(const mMotionCurvePanel::VisibleSeries& series)
    {
        if (!series.isValid())
            return false;

        auto* curveWin = mCurveWindow::getInstance();
        curveWin->updateMultiCurves(series.xs, series.ys, PlotView::LineChart, series.titles, true, true);

        auto* plotView = curveWin->getPlotView();
        if (plotView) {
            // 应用每条曲线的存储颜色
            for (int i = 0; i < series.titles.size(); ++i) {
                PlotView::CurveSettings settings = plotView->getCurveSettings(series.titles[i]);
                settings.lineColor = series.colors[i];
                settings.symbolColor = series.colors[i];
                plotView->setCurveStyle(series.titles[i], settings);
            }

            PlotView::AxisSettings xAxis = plotView->getAxisSettings(PlotView::X_Bottom);
            xAxis.title = series.xAxisTitle.isEmpty() ? QStringLiteral("时间(s)") : series.xAxisTitle;
            plotView->setAxisSettings(PlotView::X_Bottom, xAxis);

            PlotView::AxisSettings yAxis = plotView->getAxisSettings(PlotView::Y_Left);
            yAxis.title = series.titles.size() == 1 ? series.titles.first() : QStringLiteral("数值");
            plotView->setAxisSettings(PlotView::Y_Left, yAxis);

            if (QwtPlot* qwt = plotView->getQwtPlot()) {
                const int plotH = std::max(80, plotView->height());
                const int maxMajorY = std::clamp(plotH / 38, 3, 8);
                qwt->setAxisMaxMajor(QwtPlot::yLeft, maxMajorY);
                qwt->setAxisMaxMinor(QwtPlot::yLeft, maxMajorY <= 4 ? 2 : 4);
            }

            plotView->rescaleAxes();
        }

        mDockLayoutManager::getInstance()->activateDock("Curve");
        return true;
    }

    void mMotionCurvePanel::refreshPlotCurves()
    {
        auto* scenario = getScenario();
        const auto visible = collectVisibleSeries();
        refreshSignalAnalysisTable();

        if (!scenario || !scenario->hasResult() || !visible.isValid()) {
            mCurveWindow::getInstance()->clearAllPlot();
            return;
        }

        applySeriesToPlot(visible);
    }

    bool mMotionCurvePanel::displayScenarioCurves(int scenarioId)
    {
        if (!getCVM || !MxMotionExt::mxMotionModel(getCVM->getModelData()))
            return false;

        auto scenario = MxMotionExt::mxMotionModel(MxMotionExt::mxMotionModel(getCVM->getModelData()))->getManager<MechMotionData::mMotionScenarioManager>(
            Physical_MotionScenario).getData(scenarioId);

        const auto series = collectSeries(scenario);
        if (!scenario || !scenario->hasResult() || !series.isValid()) {
            // 该方案没有可显示的曲线配置，清掉曲线窗避免残留其他方案的数据
            mCurveWindow::getInstance()->clearAllPlot();
            return false;
        }

        return applySeriesToPlot(series);
    }

    void mMotionCurvePanel::onAddCurve()
    {
        if (m_comboObject->count() == 0 || m_comboVarComp->count() == 0) return;

        auto* scenario = getScenario();
        if (!scenario) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("未找到当前求解方案，无法添加曲线。"));
            return;
        }

        if (!scenario->hasResult()) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("当前方案没有求解结果，无法添加曲线。"));
            return;
        }

        MechMotionData::mMotionCurveRequest req = collectRequestFromUI();
        if (req.m_sourceId < 0) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的曲线来源对象。"));
            return;
        }

        // 传感器源需解析到有效且启用的传感器定义（无传感器时下拉为空，sourceId 会取到 0）
        if (req.m_sourceType == MechMotionData::CurveSourceType::Sensor) {
            const MechMotionData::mMotionSensorBase* sensor = findSensor(req.m_sourceId);
            if (!sensor || !sensor->isEnabled()) {
                MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的传感器。"));
                return;
            }
        }

        if (req.m_sourceType == MechMotionData::CurveSourceType::Controller) {
            const MechMotionData::mMotionControllerBase* controller = findController(req.m_sourceId);
            if (!controller || !controller->isEnabled()) {
                MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("请选择有效的控制器。"));
                return;
            }
        }

        // 同源同变量同分量去重
        for (const auto& item : scenario->getCurveRequests()) {
            if (curveIdentity(item,m_scenarioId) == curveIdentity(req,m_scenarioId)) {
                MechMainWindow::mFramelessMessageBox::information(MxMotionExt::motionDialogParent(this), tr("提示"), tr("该曲线已在列表中。"));
                return;
            }
        }

        const QString base = req.m_requestName.isEmpty() ? req.getFullLabel() : req.m_requestName;
        req.m_requestName = uniqueCurveTitle(base);
        req.m_visible = true;
        req.m_color = autoColorFor(static_cast<int>(scenario->getCurveRequests().size()));

        scenario->addCurveRequest(req);
        {
            const QSignalBlocker blockerName(m_editCurveName);
            m_editCurveName->clear();
        }
        m_curveNameEditedByUser = false;
        rebuildCurveList();
        refreshPlotCurves();
        notifyCurveRequestChanged(m_scenarioId);
    }

    void mMotionCurvePanel::onClearCurves()
    {
        auto* scenario = getScenario();
        if (!scenario) return;

        scenario->clearCurveRequests();
        rebuildCurveList();
        refreshPlotCurves();
        notifyCurveRequestChanged(m_scenarioId);
    }

    bool mMotionCurvePanel::exportVisibleSeriesToCsv(const QString& fileName) const
    {
        if (fileName.isEmpty())
            return false;
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult())
            return false;

        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
            return false;

        QFile file(fileName);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return false;

        QTextStream out(&file);
        out.setCodec("UTF-8");

        // 表头：当前横轴变量（时间或选定结果通道）+ 每条可见曲线一列
        const QString xHeader = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间(s)") : visible.xAxisTitle;
        out << xHeader;
        for (const QString& title : visible.titles) {
            out << "," << title;
        }
        out << "\n";

        const QVector<double>& master = visible.xs.first();
        const int curveCount = visible.xs.size();
        const int count = master.size();
        if (count > 0) {
            const int interval = m_spinExportInterval ? m_spinExportInterval->value() : 0;
            auto writeRow = [&](int i) {
                out << QString::number(master[i], 'g', 15);
                for (int c = 0; c < curveCount; ++c) {
                    double value = 0.0;
                    if (visible.isXYMode || (visible.xs[c].size() == count && i < visible.ys[c].size()
                        && std::abs(visible.xs[c][i] - master[i]) <= 1e-12)) {
                        value = (i < visible.ys[c].size()) ? visible.ys[c][i] : 0.0;
                    } else {
                        value = valueAtTime(visible.xs[c], visible.ys[c], master[i]);
                    }
                    out << "," << QString::number(value, 'g', 15);
                }
                out << "\n";
            };

            if (interval <= 0) {
                for (int i = 0; i < count; ++i)
                    writeRow(i);
            }
            else {
                for (int i = 0; i < count; i += (interval + 1))
                    writeRow(i);
                const int lastIdx = count - 1;
                if ((lastIdx % (interval + 1)) != 0)
                    writeRow(lastIdx);
            }
        }

        file.close();
        return true;
    }

    void mMotionCurvePanel::onExportCurve()
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult()) {
            return;
        }

        const auto visible = collectVisibleSeries();
        if (!visible.isValid()) {
            MechMainWindow::mFramelessMessageBox::warning(MxMotionExt::motionDialogParent(this), tr("提示"), tr("曲线列表为空或没有可见曲线，无法导出。"));
            return;
        }

        // 默认目录
        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        QFileInfo info(defaultDir);
        if (defaultDir.isEmpty() || !info.exists())
        {
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();
        }

        QString filesuffix = tr("CSV(*.csv);;TXT(*.txt)");
        QString fileName = QFileDialog::getSaveFileName(
            this,
            tr("导出曲线数据"),
            defaultDir,
            filesuffix
        );

        if (fileName.isEmpty()) return;
        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(fileName).absolutePath();
        exportVisibleSeriesToCsv(fileName);
    }

    bool mMotionCurvePanel::exportVisibleSeriesToImage(
        const QString& fileName,
        QSize pixelSize,
        QString* outError) const
    {
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("曲线列表为空或没有可见曲线，无法导出曲线图片。");
            return false;
        }

        MxMotionExt::PublicationCurveSeries pub;
        if (auto* sc = getScenario())
            pub.chartTitle = sc->getName().trimmed();
        pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
        pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
        pub.xs = visible.xs;
        pub.ys = visible.ys;
        pub.titles = visible.titles;
        pub.colors = visible.colors;
        pub.showPeakAnnotations = !visible.isXYMode;
        return MxMotionExt::MotionMediaExporter::exportPublicationSeriesToFile(fileName, pub, pixelSize, outError);
    }

    void mMotionCurvePanel::onExportCurveImage()
    {
        const auto visible = collectVisibleSeries();
        MxMotionExt::PublicationCurveSeries pub;
        QString baseName = QStringLiteral("motion_curve");
        if (auto* sc = getScenario())
        {
            pub.chartTitle = sc->getName().trimmed();
            if (!pub.chartTitle.isEmpty())
                baseName = pub.chartTitle;
        }
        pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
        pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
        pub.xs = visible.xs;
        pub.ys = visible.ys;
        pub.titles = visible.titles;
        pub.colors = visible.colors;
        pub.showPeakAnnotations = !visible.isXYMode;
        MxMotionExt::MotionMediaExporter::exportPublicationSeriesInteractive(this, pub, baseName);
    }

    void mMotionCurvePanel::onTimeRangeChanged()
    {
        if (m_scenarioId < 0) return;
        refreshPlotCurves();
    }

    void mMotionCurvePanel::onUIChanged()
    {
        if(m_restoringRequest)return;
        auto* scenario = getScenario();
        if (!scenario) return;

        scenario->setCurrentCurveRequest(collectRequestFromUI());
        notifyCurveRequestChanged(m_scenarioId);
    }

    void mMotionCurvePanel::applyRequestToUI(const MechMotionData::mMotionCurveRequest& req)
    {
        const QScopedValueRollback<bool> restoring(m_restoringRequest,true);
        const QSignalBlocker blockerSrc(m_comboSourceType);
        const QSignalBlocker blockerObj(m_comboObject);
        const QSignalBlocker blockerVar(m_comboVarComp);
        const QSignalBlocker blockerName(m_editCurveName);

        // 恢复源类型（将底层 CurveSourceType 映射回对应的商软大类）
        const bool isGaugeReq = mMotionResultQueryService::isVirtualStrainGaugeRequest(req);
        CurveSourceType resolvedType = req.m_sourceType;
        if (!isGaugeReq && resolvedType == CurveSourceType::NativeChannel && !req.m_nativeSource.isEmpty()) {
            const CurveSourceType inferred = mMotionCurveRequest::sourceTypeFromName(req.m_nativeSource);
            if (inferred != CurveSourceType::NativeChannel)
                resolvedType = inferred;
        }
        const int targetSourceCode = isGaugeReq ? kVirtualGaugeSourceUiCode : static_cast<int>(resolvedType);
        const int targetGroupCode = groupCodeForSourceType(targetSourceCode);

        int typeIdx = m_comboSourceType->findData(targetGroupCode);
        if (typeIdx < 0) {
            const QString groupText = (targetGroupCode == kCustomChannelGroupCode)
                ? tr("其他结果通道")
                : sourceGroupLabel(static_cast<CurveSourceGroup>(targetGroupCode));
            m_comboSourceType->addItem(groupText, targetGroupCode);
            typeIdx = m_comboSourceType->count() - 1;
        }
        if (typeIdx >= 0) {
            m_comboSourceType->setCurrentIndex(typeIdx);
            if (targetGroupCode != kCustomChannelGroupCode)
                populateObjectCombo(static_cast<CurveSourceGroup>(targetGroupCode));
            else
                m_comboObject->clear();
        }

        if (isGaugeReq && m_comboGaugeMode && m_spinGaugeNode) {
            const QSignalBlocker blkMode(m_comboGaugeMode);
            const QSignalBlocker blkSpin(m_spinGaugeNode);
            if (req.m_nativeComponent < 0) {
                m_comboGaugeMode->setCurrentIndex(0);
                m_spinGaugeNode->setEnabled(false);
            } else {
                m_comboGaugeMode->setCurrentIndex(1);
                m_spinGaugeNode->setEnabled(true);
                m_spinGaugeNode->setValue(req.m_nativeComponent);
            }
        }

        // 恢复对象（同时按精确子类型 + ID 匹配，防止聚合大类下不同子类型 ID 冲突）
        if (req.m_sourceId >= 0) {
            int objIdx = findObjectIndex(targetSourceCode, req.m_sourceId);
            if (objIdx < 0)
                objIdx = m_comboObject->findData(req.m_sourceId);
            if (objIdx < 0 && req.isNativeChannel()) {
                const QString rawName = req.m_sourceName.isEmpty() ? QString::number(req.m_sourceId) : req.m_sourceName;
                m_comboObject->addItem(rawName + tr("（结果不可用）"), req.m_sourceId);
                objIdx = m_comboObject->count() - 1;
                m_comboObject->setItemData(objIdx, targetSourceCode, objectSourceTypeRole);
                m_comboObject->setItemData(objIdx, rawName, objectRawNameRole);
            }
            if (objIdx >= 0)
                m_comboObject->setCurrentIndex(objIdx);
        }

        // 变量下拉依赖所选对象子类型与实例，恢复对象后统一重建
        populateVarCompCombo(targetSourceCode);

        // 恢复变量-分量
        QPair<int, int> target(static_cast<int>(req.m_variable), static_cast<int>(req.m_component));
        bool matched=false;
        for (int i = 0; i < m_comboVarComp->count(); ++i) {
            QPair<int, int> p = m_comboVarComp->itemData(i).value<QPair<int, int>>();
            const auto native=m_comboVarComp->itemData(i,nativeChannelRole).toJsonObject();
            if (isGaugeReq ? native.value("variable").toString()==req.m_nativeVariable
                : (req.isNativeChannel() ? native.value("variable").toString()==req.m_nativeVariable
                && native.value("component").toInt(-2)==req.m_nativeComponent : p == target)) {
                m_comboVarComp->setCurrentIndex(i);
                matched=true;
                break;
            }
        }
        if(!matched && req.isNativeChannel()) {
            m_comboVarComp->addItem(req.m_nativeVariable+tr("（结果不可用）"),QVariant::fromValue(target));
            const int index=m_comboVarComp->count()-1;
            m_comboVarComp->setItemData(index,QJsonObject{{"sourceType",req.m_nativeSource},{"sourceId",req.m_sourceId},
                {"variable",req.m_nativeVariable},{"component",req.m_nativeComponent}},nativeChannelRole);
            m_comboVarComp->setCurrentIndex(index);
        }

        // 恢复曲线名称
        m_editCurveName->setText(req.m_requestName);
        m_curveNameEditedByUser = false;
        refreshVirtualGaugeSection();
    }

    MechMotionData::mMotionCurveRequest mMotionCurvePanel::collectRequestFromUI() const
    {
        MechMotionData::mMotionCurveRequest req;
        if (isVirtualGaugeUiSelected()) {
            req.m_sourceType = MechMotionData::CurveSourceType::NativeChannel;
            req.m_sourceId = getSelectedObjectId();
            req.m_sourceName = getSelectedObjectName();
            req.m_variable = MechMotionData::CurveVariable::NativeChannel;
            req.m_component = MechMotionData::CurveComponent::Magnitude;
            const auto vc = getSelectedVarComp();
            const int nodeParam = selectedVirtualGaugeNodeParam();
            req.m_nativeSource = QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource);
            req.m_nativeVariable = vc.nativeChannel.value("variable").toString(QStringLiteral("VonMisesStress"));
            req.m_nativeComponent = nodeParam;
            const QString nodeTag = (nodeParam < 0)
                ? QStringLiteral("热点")
                : QStringLiteral("节点#%1").arg(nodeParam + 1);
            req.m_nativeVariableLabel = QStringLiteral("%1 · %2").arg(nodeTag, vc.label);
            req.m_requestName = m_editCurveName->text().trimmed();
            return req;
        }
        req.m_sourceType = static_cast<MechMotionData::CurveSourceType>(getSelectedSourceTypeCode());
        req.m_sourceId = getSelectedObjectId();
        req.m_sourceName = getSelectedObjectName();
        auto vc = getSelectedVarComp();
        req.m_variable = vc.variable;
        req.m_component = vc.component;
        req.m_requestName = m_editCurveName->text().trimmed();
        const auto* scenario=getScenario();
        bool restoreNativeRequest=false;
        if(scenario && scenario->hasCurrentCurveRequest()) {
            const auto& current=scenario->getCurrentCurveRequest();
            restoreNativeRequest=current.isNativeChannel() && current.m_sourceType==req.m_sourceType
                && current.m_sourceId==req.m_sourceId
                && current.m_nativeSource==vc.nativeChannel.value("sourceType").toString()
                && current.m_nativeVariable==vc.nativeChannel.value("variable").toString()
                && current.m_nativeComponent==vc.nativeChannel.value("component").toInt(-2);
        }
        // Existing items keep the original typed queries (including continuous sensor
        // angles). Metadata also restores imported native requests without adding a
        // second, visually identical choice to the original variable combo.
        if(!vc.nativeChannel.isEmpty()
            && (!vc.nativeChannel.value("legacyItem").toBool() || restoreNativeRequest)) {
            req.m_nativeSource=vc.nativeChannel.value("sourceType").toString();
            req.m_nativeVariable=vc.nativeChannel.value("variable").toString();
            req.m_nativeComponent=vc.nativeChannel.value("component").toInt();
            req.m_nativeVariableLabel=vc.nativeChannel.value("displayLabel").toString(vc.label);
        }
        if(scenario && scenario->hasCurrentCurveRequest()
            && curveIdentity(scenario->getCurrentCurveRequest(),m_scenarioId)==curveIdentity(req,m_scenarioId))
            req.m_originalJson=scenario->getCurrentCurveRequest().m_originalJson;
        return req;
    }

    bool mMotionCurvePanel::isVirtualGaugeUiSelected() const
    {
        return m_comboObject && m_comboObject->currentIndex() >= 0
            && m_comboObject->currentData(objectSourceTypeRole).toInt() == kVirtualGaugeSourceUiCode;
    }

    int mMotionCurvePanel::selectedVirtualGaugeNodeParam() const
    {
        if (!m_comboGaugeMode || m_comboGaugeMode->currentData().toInt() < 0)
            return mMotionResultQueryService::kAutoPeakHotspotNode;
        return m_spinGaugeNode ? m_spinGaugeNode->value() : 0;
    }

    MxMotionExt::FlexDynamicQuantity mMotionCurvePanel::selectedVirtualGaugeQuantity() const
    {
        if (m_comboGaugeQty && m_comboGaugeQty->currentData().isValid())
            return static_cast<MxMotionExt::FlexDynamicQuantity>(m_comboGaugeQty->currentData().toInt());
        return MxMotionExt::FlexDynamicQuantity::VonMisesStress;
    }

    void mMotionCurvePanel::refreshVirtualGaugeSection()
    {
        if (!m_foldVirtualGauge)
            return;

        auto* scenario = getScenario();
        const auto* result = (scenario && scenario->hasResult()) ? scenario->getResult() : nullptr;
        const bool hasSolvedFlex = (result && !result->m_flexBodies.isEmpty());
        const bool showSection = hasSolvedFlex || isVirtualGaugeUiSelected();
        m_foldVirtualGauge->setVisible(showSection);
        if (!showSection)
        {
            clearVirtualGauge3dProbe();
            return;
        }

        // 同步虚拟应变片柔性体下拉列表
        const int prevBody = m_comboGaugeBody->currentData().isValid() ? m_comboGaugeBody->currentData().toInt() : -1;
        {
            const QSignalBlocker blk(m_comboGaugeBody);
            m_comboGaugeBody->clear();
            if (result)
            {
                for (const auto& fb : result->m_flexBodies)
                {
                    QString label = fb.m_name.trimmed();
                    if (label.isEmpty())
                        label = QStringLiteral("柔性体_%1").arg(fb.m_bodyId);
                    m_comboGaugeBody->addItem(label, fb.m_bodyId);
                }
            }
            const int targetBody = isVirtualGaugeUiSelected() ? getSelectedObjectId() : prevBody;
            const int foundIdx = m_comboGaugeBody->findData(targetBody);
            if (foundIdx >= 0)
                m_comboGaugeBody->setCurrentIndex(foundIdx);
        }

        if (isVirtualGaugeUiSelected() && m_comboVarComp->currentIndex() >= 0
            && m_comboVarComp->currentIndex() < m_comboGaugeQty->count())
        {
            const QSignalBlocker blk(m_comboGaugeQty);
            m_comboGaugeQty->setCurrentIndex(m_comboVarComp->currentIndex());
        }

        const int bodyId = m_comboGaugeBody->currentData().isValid() ? m_comboGaugeBody->currentData().toInt() : -1;
        if (result && bodyId >= 0)
        {
            for (const auto& fb : result->m_flexBodies)
            {
                if (fb.m_bodyId == bodyId)
                {
                    const int nNodes = std::max(1, static_cast<int>(fb.m_nodeX0.size() / 3));
                    const QSignalBlocker blkSpin(m_spinGaugeNode);
                    m_spinGaugeNode->setRange(0, nNodes - 1);
                    break;
                }
            }
        }

        const bool canEval = (hasSolvedFlex && bodyId >= 0);
        m_btnAddGaugeCurve->setEnabled(canEval);
        m_btnJumpGaugePeak->setEnabled(false);

        if (!canEval)
        {
            m_lastGaugeSummary = MxMotionExt::FlexVirtualGaugeSummary{};
            m_lblGaugeSummary->setText(QStringLiteral("待求解含柔性体方案"));
            m_lblGaugeSummary->setToolTip(QString());
            clearVirtualGauge3dProbe();
            return;
        }

        const int nodeParam = selectedVirtualGaugeNodeParam();
        const auto qty = selectedVirtualGaugeQuantity();
        MxMotionExt::FlexVirtualGaugeSummary summary;
        const auto series = mMotionResultQueryService::getFlexStrainGaugeSeries(
            result, bodyId, nodeParam, qty, &summary, getCVM ? getCVM->getModelData() : nullptr, m_scenarioId);
        m_lastGaugeSummary = summary;

        if (!series.isValid() || !summary.valid)
        {
            m_lblGaugeSummary->setText(QStringLiteral("当前测点无有效应力数据"));
            m_lblGaugeSummary->setToolTip(QString());
            clearVirtualGauge3dProbe();
            return;
        }

        if (nodeParam < 0)
        {
            const QSignalBlocker blkSpin(m_spinGaugeNode);
            m_spinGaugeNode->setValue(summary.resolvedNodeIndex);
        }
        m_spinGaugeNode->setToolTip(QStringLiteral("0基索引: %1 | 外部节点号: #%2 | 初始坐标: (%3, %4, %5) mm")
            .arg(summary.resolvedNodeIndex)
            .arg(summary.externalNodeId)
            .arg(summary.restPositionMm.x(), 0, 'f', 2)
            .arg(summary.restPositionMm.y(), 0, 'f', 2)
            .arg(summary.restPositionMm.z(), 0, 'f', 2));

        const QString u = (summary.unit == QLatin1String("-")) ? QString() : (QStringLiteral(" ") + summary.unit);
        const bool useSci = (std::abs(summary.peakValue) > 0.0 && std::abs(summary.peakValue) < 1e-2);
        const QString peakStr = QString::number(summary.peakValue, useSci ? 'e' : 'f', useSci ? 3 : 2);
        const QString ampStr = QString::number(summary.alternatingAmplitude, useSci ? 'e' : 'f', useSci ? 3 : 2);

        QString text = QStringLiteral("测点: #%1%2\n峰值: %3%4 @ %5 s\n动幅: ±%6%4")
            .arg(summary.externalNodeId)
            .arg(nodeParam < 0 ? QStringLiteral(" (热点)") : QString())
            .arg(peakStr, u)
            .arg(summary.peakTime, 0, 'f', 3)
            .arg(ampStr);
        if (summary.dominantModeNumber > 0)
        {
            text += QStringLiteral(" · 模态 #%1 (%2%)")
                .arg(summary.dominantModeNumber)
                .arg(summary.dominantModePct, 0, 'f', 1);
        }
        m_lblGaugeSummary->setText(text);
        m_lblGaugeSummary->setToolTip(text);
        m_btnJumpGaugePeak->setEnabled(true);
        updateVirtualGauge3dProbe(bodyId, summary.resolvedNodeIndex, summary.peakTime);
    }

    bool mMotionCurvePanel::addVirtualStrainGaugeCurve(
        int bodyId,
        int nodeIdxOrAutoPeak,
        MxMotionExt::FlexDynamicQuantity quantity,
        const QString& customTitle)
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult() || !MxMotionExt::isStressOrStrainQuantity(quantity))
            return false;

        QString bodyName;
        for (const auto& fb : scenario->getResult()->m_flexBodies)
        {
            if (fb.m_bodyId == bodyId)
            {
                bodyName = fb.m_name.trimmed();
                break;
            }
        }
        if (bodyName.isEmpty())
            bodyName = QStringLiteral("柔性体_%1").arg(bodyId);

        MxMotionExt::FlexVirtualGaugeSummary summary;
        const auto series = mMotionResultQueryService::getFlexStrainGaugeSeries(
            scenario->getResult(),
            bodyId,
            nodeIdxOrAutoPeak,
            quantity,
            &summary,
            getCVM ? getCVM->getModelData() : nullptr,
            m_scenarioId);
        if (!series.isValid() || !summary.valid)
            return false;
        m_lastGaugeSummary = summary;

        MechMotionData::mMotionCurveRequest req;
        req.m_sourceType = MechMotionData::CurveSourceType::NativeChannel;
        req.m_sourceId = bodyId;
        req.m_sourceName = bodyName;
        req.m_variable = MechMotionData::CurveVariable::NativeChannel;
        req.m_component = MechMotionData::CurveComponent::Magnitude;
        req.m_nativeSource = QString::fromLatin1(mMotionResultQueryService::kVirtualStrainGaugeSource);
        req.m_nativeVariable = MxMotionExt::flexQuantityKey(quantity);
        req.m_nativeComponent = nodeIdxOrAutoPeak;
        const QString nodeLabel = (nodeIdxOrAutoPeak < 0)
            ? QStringLiteral("热点#%1").arg(summary.externalNodeId)
            : QStringLiteral("节点#%1").arg(summary.externalNodeId);
        const QString qtyLabel = MxMotionExt::flexQuantityComboLabel(quantity);
        req.m_nativeVariableLabel = QStringLiteral("%1 · %2").arg(nodeLabel, qtyLabel);
        const QString baseTitle = customTitle.trimmed().isEmpty()
            ? QStringLiteral("%1 · %2").arg(bodyName, req.m_nativeVariableLabel)
            : customTitle.trimmed();

        for (const auto& item : scenario->getCurveRequests())
        {
            if (curveIdentity(item, m_scenarioId) == curveIdentity(req, m_scenarioId))
            {
                refreshPlotCurves();
                return true;
            }
        }

        req.m_requestName = uniqueCurveTitle(baseTitle);
        req.m_visible = true;
        req.m_color = autoColorFor(static_cast<int>(scenario->getCurveRequests().size()));
        scenario->addCurveRequest(req);
        rebuildCurveList();
        refreshPlotCurves();
        refreshVirtualGaugeSection();
        notifyCurveRequestChanged(m_scenarioId);
        return true;
    }

    bool mMotionCurvePanel::jumpToVirtualGaugePeakFrame()
    {
        const int scId = m_scenarioId;
        if (scId < 0 || !m_lastGaugeSummary.valid)
            return false;
        const double peakTime = m_lastGaugeSummary.peakTime;
        const int qtyCode = static_cast<int>(m_lastGaugeSummary.quantity);

        MxMotionExt::MotionPanelHub::instance()->openAnimation(scId);
        if (auto* host = MechCommon::panelHostRef())
        {
            if (auto* animPanel = qobject_cast<mMotionAnimationPanel*>(host->mainWidget()))
            {
                animPanel->setFlexContourQuantity(qtyCode);
                animPanel->setCurrentTime(peakTime);
                return true;
            }
        }
        return false;
    }

    void mMotionCurvePanel::updateVirtualGauge3dProbe(int bodyId, int nodeIdx, double /*time*/)
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        auto commonShape = getCVM->getPreRenderWidget()->getCommonShapeRender();
        auto* scenario = getScenario();
        if (!commonShape || !scenario || !scenario->hasResult())
            return;

        const double t0 = scenario->getResult()->m_frames.empty()
            ? 0.0
            : scenario->getResult()->m_frames.front().m_time;
        QVector3D pos;
        if (!mMotionResultQueryService::getFlexNodeWorldPosition(scenario->getResult(), bodyId, nodeIdx, t0, pos))
            return;

        commonShape->deletePoint(QStringLiteral("virtualStrainGauge_probe"));
        commonShape->appendPoint(
            QStringLiteral("virtualStrainGauge_probe"),
            { pos },
            QVector3D(230.0f, 36.0f, 92.0f) / 255.0f,
            9.0f);
        getCVM->getPreRenderWidget()->updatePaint();
    }

    void mMotionCurvePanel::clearVirtualGauge3dProbe()
    {
        if (!getCVM || !getCVM->getPreRenderWidget())
            return;
        if (auto commonShape = getCVM->getPreRenderWidget()->getCommonShapeRender())
        {
            commonShape->deletePoint(QStringLiteral("virtualStrainGauge_probe"));
            getCVM->getPreRenderWidget()->updatePaint();
        }
    }

    QVector<MxMotionExt::CurveStatisticalSummary> mMotionCurvePanel::currentVisibleStatistics() const
    {
        QVector<MxMotionExt::CurveStatisticalSummary> list;
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
            return list;
        list.reserve(visible.titles.size());
        for (int i = 0; i < visible.titles.size(); ++i)
        {
            list.push_back(MxMotionExt::MotionPostSignalAnalyzer::computeCurveStatistics(
                visible.xs[i], visible.ys[i], visible.titles[i]));
        }
        return list;
    }

    void mMotionCurvePanel::refreshSignalAnalysisTable()
    {
        if (!m_tableCurveStats || !m_comboSignalTarget)
            return;

        const auto stats = currentVisibleStatistics();
        const int prevIdx = m_comboSignalTarget->currentIndex();
        {
            const QSignalBlocker blk(m_comboSignalTarget);
            m_comboSignalTarget->clear();
            for (int i = 0; i < stats.size(); ++i)
                m_comboSignalTarget->addItem(stats[i].seriesTitle, i);
            if (prevIdx >= 0 && prevIdx < m_comboSignalTarget->count())
                m_comboSignalTarget->setCurrentIndex(prevIdx);
        }

        m_tableCurveStats->setRowCount(stats.size());
        auto fmtCell = [](double v) -> QString {
            if (!std::isfinite(v))
                return QStringLiteral("0");
            const double av = std::abs(v);
            if (av > 0.0 && (av < 1e-2 || av >= 1e5))
                return QString::number(v, 'e', 2);
            return QString::number(v, 'f', 3);
        };

        for (int r = 0; r < stats.size(); ++r)
        {
            const auto& st = stats[r];
            const QString tip = QStringLiteral(
                "%1\n点数: %2\n最小值: %3 @ %4 s\n最大值: %5 @ %6 s\n均值: %7 | RMS: %8\n标准差: %9 | 峰峰值: %10")
                .arg(st.seriesTitle)
                .arg(st.sampleCount)
                .arg(QString::number(st.minVal, 'g', 6), QString::number(st.minTime, 'f', 3),
                     QString::number(st.maxVal, 'g', 6), QString::number(st.maxTime, 'f', 3),
                     QString::number(st.meanVal, 'g', 6), QString::number(st.rmsVal, 'g', 6),
                     QString::number(st.stdDev, 'g', 6), QString::number(st.peakToPeak, 'g', 6));

            const QStringList cols = {
                st.seriesTitle,
                fmtCell(st.minVal),
                fmtCell(st.maxVal),
                fmtCell(st.meanVal),
                fmtCell(st.rmsVal),
                fmtCell(st.peakToPeak)
            };
            for (int c = 0; c < cols.size(); ++c)
            {
                auto* item = new QTableWidgetItem(cols[c]);
                item->setToolTip(tip);
                if (c > 0)
                    item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
                m_tableCurveStats->setItem(r, c, item);
            }
        }
    }

    bool mMotionCurvePanel::plotActiveCurveFftSpectrum(
        int visibleCurveIndex,
        MxMotionExt::FftVibroAcousticResult* outResult,
        QString* outError)
    {
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("当前没有可见的结果曲线，请先添加至少一条时程曲线。");
            return false;
        }

        int idx = visibleCurveIndex;
        if (idx < 0 && m_comboSignalTarget)
            idx = m_comboSignalTarget->currentIndex();
        if (idx < 0 || idx >= visible.titles.size())
            idx = 0;

        QString err;
        const auto fft = MxMotionExt::MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(
            visible.xs[idx], visible.ys[idx], visible.titles[idx], 0.04, 0.65, &err);
        if (!fft.valid)
        {
            if (outError)
                *outError = err;
            return false;
        }

        m_lastFftResult = fft;
        if (outResult)
            *outResult = fft;

        VisibleSeries specSeries;
        specSeries.xs.push_back(fft.freqHz);
        specSeries.ys.push_back(fft.amplitude);
        specSeries.titles.push_back(QStringLiteral("[FFT幅值谱] %1").arg(visible.titles[idx]));
        specSeries.colors.push_back(QColor(220, 38, 38));
        specSeries.xAxisTitle = QStringLiteral("频率 (Hz)");
        specSeries.isXYMode = true;
        applySeriesToPlot(specSeries);

        if (m_lblSignalDiagnostics)
        {
            const QString diag = fft.summaryLine();
            m_lblSignalDiagnostics->setText(diag);
            m_lblSignalDiagnostics->setToolTip(diag);
        }
        return true;
    }

    bool mMotionCurvePanel::importTestCsvAndOverlay(
        const QString& csvFilePath,
        int visibleCurveIndex,
        int valueColumnIndex,
        MxMotionExt::TestDataComparisonResult* outResult,
        QString* outError)
    {
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
        {
            if (outError)
                *outError = QStringLiteral("当前没有可见的仿真曲线，请先添加目标仿真通道后再导入试验数据对比。");
            return false;
        }

        int idx = visibleCurveIndex;
        if (idx < 0 && m_comboSignalTarget)
            idx = m_comboSignalTarget->currentIndex();
        if (idx < 0 || idx >= visible.titles.size())
            idx = 0;

        QString err;
        const auto cmp = MxMotionExt::MotionPostSignalAnalyzer::compareWithExternalCsv(
            visible.xs[idx], visible.ys[idx], csvFilePath, valueColumnIndex, &err);
        if (!cmp.valid)
        {
            if (outError)
                *outError = err;
            return false;
        }

        m_lastTestCompare = cmp;
        if (outResult)
            *outResult = cmp;

        VisibleSeries overlay = visible;
        overlay.xs.push_back(cmp.expT);
        overlay.ys.push_back(cmp.expY);
        overlay.titles.push_back(cmp.seriesName);
        overlay.colors.push_back(QColor(16, 185, 129));
        applySeriesToPlot(overlay);

        if (m_lblSignalDiagnostics)
        {
            const QString diag = cmp.summaryLine();
            m_lblSignalDiagnostics->setText(diag);
            m_lblSignalDiagnostics->setToolTip(diag);
        }
        return true;
    }

    bool mMotionCurvePanel::buildAnalysisReportPayload(
        MxMotionExt::AnalysisReportPayload& payload,
        QString* outError)
    {
        auto* scenario = getScenario();
        if (!scenario || !scenario->hasResult())
        {
            if (outError)
                *outError = QStringLiteral("当前方案尚未求解，无法生成仿真分析报告。");
            return false;
        }

        payload = MxMotionExt::AnalysisReportPayload{};
        payload.scenarioName = scenario->getName().trimmed();
        payload.totalTimeSec = scenario->getResult()->getTotalTime();
        payload.frameCount = static_cast<int>(scenario->getResult()->getFrameCount());
        payload.stepSizeSec = (payload.frameCount > 1)
            ? (payload.totalTimeSec / static_cast<double>(payload.frameCount - 1))
            : scenario->getStepSize();

        if (getCVM && getCVM->getModelData())
        {
            auto* md = getCVM->getModelData();
            payload.modelName = md->getModelDataName().trimmed();
            auto& rec = MxMotionExt::MotionModelStore::instance().ensure(md->getModelDataID());
            const QJsonObject scExt = rec.extDoc.entity(QStringLiteral("scenarios"), m_scenarioId);
            const QString aType = scExt.value(QStringLiteral("analysisType")).toString(QStringLiteral("Dynamic"));
            if (aType == QLatin1String("Kinematic"))
                payload.analysisTypeLabel = QStringLiteral("运动学与逆动力学分析");
            else if (aType == QLatin1String("Static"))
                payload.analysisTypeLabel = QStringLiteral("静平衡分析");
            else if (aType == QLatin1String("QuasiStatic"))
                payload.analysisTypeLabel = QStringLiteral("准静态分析");
            else if (aType == QLatin1String("LinearEigen"))
                payload.analysisTypeLabel = QStringLiteral("线性化特征值分析");
            else
                payload.analysisTypeLabel = QStringLiteral("瞬态动力学分析");

            const auto itRes = rec.solvedResults.find(m_scenarioId);
            if (itRes != rec.solvedResults.end() && itRes->second)
                payload.solverDiagnostics = itRes->second->diagnostics.join(QStringLiteral("\n"));

            const auto& edoc = rec.extDoc;
            payload.topologySummary = {
                {QStringLiteral("刚体与地面构件"), QString::number(edoc.collection(QStringLiteral("bodies")).size())},
                {QStringLiteral("模态与有限元柔体"), QString::number(
                    edoc.collection(QStringLiteral("autoFlexBodies")).size() +
                    edoc.collection(QStringLiteral("importedMnfBodies")).size())},
                {QStringLiteral("运动副与耦合副"), QString::number(
                    edoc.collection(QStringLiteral("joints")).size() +
                    edoc.collection(QStringLiteral("couplings")).size())},
                {QStringLiteral("驱动与轨迹约束"), QString::number(
                    edoc.collection(QStringLiteral("drives")).size() +
                    edoc.collection(QStringLiteral("bodyDrives")).size())},
                {QStringLiteral("弹簧/止挡/载荷力元"), QString::number(
                    edoc.collection(QStringLiteral("springs")).size() +
                    edoc.collection(QStringLiteral("softStops")).size() +
                    edoc.collection(QStringLiteral("vectorForces")).size() +
                    edoc.collection(QStringLiteral("scalarForces")).size() +
                    edoc.collection(QStringLiteral("scalarTorques")).size())},
                {QStringLiteral("接触与机电液元件"), QString::number(
                    edoc.collection(QStringLiteral("contacts")).size() +
                    edoc.collection(QStringLiteral("electricMotors")).size() +
                    edoc.collection(QStringLiteral("hydraulicCylinders")).size() +
                    edoc.collection(QStringLiteral("ehaActuators")).size() +
                    edoc.collection(QStringLiteral("emaActuators")).size())}
            };
        }

        payload.curveStats = currentVisibleStatistics();
        payload.viewportSnapshot = MxMotionExt::MotionMediaExporter::captureActiveViewportImage(
            1.0, 960, 540, payload.scenarioName);

        const auto visible = collectVisibleSeries();
        if (visible.isValid())
        {
            MxMotionExt::PublicationCurveSeries pub;
            pub.chartTitle = payload.scenarioName;
            pub.xAxisTitle = visible.xAxisTitle.isEmpty() ? QStringLiteral("时间 (s)") : visible.xAxisTitle;
            pub.yAxisTitle = (visible.titles.size() == 1) ? visible.titles.first() : QStringLiteral("响应量");
            pub.xs = visible.xs;
            pub.ys = visible.ys;
            pub.titles = visible.titles;
            pub.colors = visible.colors;
            pub.showPeakAnnotations = !visible.isXYMode;

            QImage chartImg(1200, 680, QImage::Format_ARGB32_Premultiplied);
            chartImg.fill(Qt::white);
            {
                QPainter p(&chartImg);
                MxMotionExt::MotionMediaExporter::renderPublicationSeriesChart(p, QRectF(0, 0, 1200, 680), pub);
            }
            payload.curveChartImage = chartImg;

            if (m_lastFftResult.valid)
                payload.fftResult = m_lastFftResult;
            else
                payload.fftResult = MxMotionExt::MotionPostSignalAnalyzer::computeFftAndVibroAcoustics(
                    visible.xs.first(), visible.ys.first(), visible.titles.first());

            if (payload.fftResult.valid && !payload.fftResult.freqHz.isEmpty())
            {
                MxMotionExt::PublicationCurveSeries fftPub;
                fftPub.chartTitle = QStringLiteral("%1 - 单边幅值频谱").arg(payload.fftResult.sourceSeriesTitle);
                fftPub.subtitle = payload.fftResult.summaryLine();
                fftPub.xAxisTitle = QStringLiteral("频率 (Hz)");
                fftPub.yAxisTitle = QStringLiteral("单边幅值");
                fftPub.xs.push_back(payload.fftResult.freqHz);
                fftPub.ys.push_back(payload.fftResult.amplitude);
                fftPub.titles.push_back(QStringLiteral("FFT 幅值谱"));
                fftPub.colors.push_back(QColor(220, 38, 38));
                fftPub.showPeakAnnotations = true;

                QImage fftImg(1200, 620, QImage::Format_ARGB32_Premultiplied);
                fftImg.fill(Qt::white);
                {
                    QPainter p(&fftImg);
                    MxMotionExt::MotionMediaExporter::renderPublicationSeriesChart(p, QRectF(0, 0, 1200, 620), fftPub);
                }
                payload.spectrumChartImage = fftImg;
            }
        }

        if (m_lastTestCompare.valid)
            payload.testComparison = m_lastTestCompare;
        if (m_lastGaugeSummary.valid && m_lblGaugeSummary)
            payload.flexHotspotSummary = m_lblGaugeSummary->text();

        return true;
    }

    bool mMotionCurvePanel::exportScenarioAnalysisReport(
        const QString& reportFilePath,
        QString* outError)
    {
        MxMotionExt::AnalysisReportPayload payload;
        if (!buildAnalysisReportPayload(payload, outError))
            return false;
        return MxMotionExt::MotionPostSignalAnalyzer::exportAnalysisReport(reportFilePath, payload, outError);
    }

    void mMotionCurvePanel::onPlotFftSpectrum()
    {
        QString err;
        if (!plotActiveCurveFftSpectrum(-1, nullptr, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("频谱与振动噪声评估"),
                err.isEmpty() ? tr("无法生成 FFT 频谱，请先添加并显示至少一条时程曲线。") : err);
        }
    }

    void mMotionCurvePanel::onImportTestCsvInteractive()
    {
        const auto visible = collectVisibleSeries();
        if (!visible.isValid())
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("导入试验数据对比"),
                tr("请先在曲线列表中添加至少一条仿真结果曲线，再导入外部试验 CSV/TXT 数据做同图对比。"));
            return;
        }

        QString defaultDir = MAppConfiguration::mAppConfiguration::getInstance()->_recentDir;
        if (defaultDir.isEmpty() || !QFileInfo::exists(defaultDir))
            defaultDir = QDir(qApp->applicationDirPath() + "/../WorkingDir").absolutePath();

        const QString csvPath = QFileDialog::getOpenFileName(
            MxMotionExt::motionDialogParent(this),
            tr("选择外部试验实测数据文件 (时间, 响应列)"),
            defaultDir,
            tr("试验数据文件 (*.csv *.txt *.dat);;所有文件 (*.*)"));
        if (csvPath.isEmpty())
            return;

        MAppConfiguration::mAppConfiguration::getInstance()->_recentDir = QFileInfo(csvPath).absolutePath();
        QString err;
        MxMotionExt::TestDataComparisonResult cmp;
        if (!importTestCsvAndOverlay(csvPath, -1, 1, &cmp, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("试验数据对比失败"),
                err);
            return;
        }
        MechMainWindow::mFramelessMessageBox::information(
            MxMotionExt::motionDialogParent(this),
            tr("试验数据同屏对比完成"),
            cmp.summaryLine());
    }

    void mMotionCurvePanel::onExportAnalysisReportInteractive()
    {
        MxMotionExt::AnalysisReportPayload payload;
        QString err;
        if (!buildAnalysisReportPayload(payload, &err))
        {
            MechMainWindow::mFramelessMessageBox::warning(
                MxMotionExt::motionDialogParent(this),
                tr("生成分析报告"),
                err.isEmpty() ? tr("当前方案尚未求解，请先完成求解后再导出后处理分析报告。") : err);
            return;
        }

        MxMotionExt::MotionReportBuilderDialog dlg(payload, MxMotionExt::motionDialogParent(this));
        dlg.exec();
    }

}
