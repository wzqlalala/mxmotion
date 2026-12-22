#include "mMotionCurveRequest.h"
#include "MxMotionResultLabels.h"

namespace MechMotionData {

    CurveSourceType mMotionCurveRequest::sourceTypeFromName(const QString& name) {
        static const std::pair<const char*, CurveSourceType> extraAliases[] = {
            {"BodyDrive", CurveSourceType::BodyDrive}, {"bodyDrives", CurveSourceType::BodyDrive},
            {"ImportedMnfBody", CurveSourceType::ImportedMnfBody}, {"importedMnfBodies", CurveSourceType::ImportedMnfBody},
            {"HydraulicCylinder", CurveSourceType::HydraulicCylinder}, {"hydraulicCylinders", CurveSourceType::HydraulicCylinder},
            {"HydraulicMotor", CurveSourceType::HydraulicMotor}, {"hydraulicMotors", CurveSourceType::HydraulicMotor},
            {"HydraulicNode", CurveSourceType::HydraulicNode}, {"hydraulicNodes", CurveSourceType::HydraulicNode},
            {"HydraulicComponent", CurveSourceType::HydraulicComponent}, {"hydraulicComponents", CurveSourceType::HydraulicComponent},
            {"PowerSupply", CurveSourceType::PowerSupply}, {"powerSupplies", CurveSourceType::PowerSupply},
            {"Inverter", CurveSourceType::Inverter}, {"inverters", CurveSourceType::Inverter},
            {"ElectricMotor", CurveSourceType::ElectricMotor}, {"electricMotors", CurveSourceType::ElectricMotor},
            {"EhaActuator", CurveSourceType::EhaActuator}, {"ehaActuators", CurveSourceType::EhaActuator},
            {"EmaActuator", CurveSourceType::EmaActuator}, {"emaActuators", CurveSourceType::EmaActuator},
            {"Contact", CurveSourceType::Contact}, {"contacts", CurveSourceType::Contact},
            {"FlexibleCable", CurveSourceType::FlexibleCable}, {"flexibleCables", CurveSourceType::FlexibleCable},
            {"PulleyCable", CurveSourceType::PulleyCable}, {"pulleyCables", CurveSourceType::PulleyCable},
            {"AircraftStrut", CurveSourceType::AircraftStrut}, {"aircraftStruts", CurveSourceType::AircraftStrut}
        };
        for (const auto& kv : extraAliases)
            if (name == QLatin1String(kv.first))
                return kv.second;
        static const char* aliases[]{"Marker","Body","Joint","Drive","Coupling","Sensor","Controller",
            "Spring","SoftStop","TensionCable","VectorForce","ScalarForce","ScalarTorque",
            "ThreePointForce","ThreePointTorque","AutoFlexBody"};
        for(int i=0;i<16;++i)if(name==QLatin1String(aliases[i]) || name==collectionForSource(static_cast<CurveSourceType>(i)))
            return static_cast<CurveSourceType>(i);
        return CurveSourceType::NativeChannel;
    }

    QString mMotionCurveRequest::collectionForSource(CurveSourceType type) {
        switch (type) {
        case CurveSourceType::BodyDrive: return QStringLiteral("bodyDrives");
        case CurveSourceType::ImportedMnfBody: return QStringLiteral("importedMnfBodies");
        case CurveSourceType::HydraulicCylinder: return QStringLiteral("hydraulicCylinders");
        case CurveSourceType::HydraulicMotor: return QStringLiteral("hydraulicMotors");
        case CurveSourceType::HydraulicNode: return QStringLiteral("hydraulicNodes");
        case CurveSourceType::HydraulicComponent: return QStringLiteral("hydraulicComponents");
        case CurveSourceType::PowerSupply: return QStringLiteral("powerSupplies");
        case CurveSourceType::Inverter: return QStringLiteral("inverters");
        case CurveSourceType::ElectricMotor: return QStringLiteral("electricMotors");
        case CurveSourceType::EhaActuator: return QStringLiteral("ehaActuators");
        case CurveSourceType::EmaActuator: return QStringLiteral("emaActuators");
        case CurveSourceType::Contact: return QStringLiteral("contacts");
        case CurveSourceType::FlexibleCable: return QStringLiteral("flexibleCables");
        case CurveSourceType::PulleyCable: return QStringLiteral("pulleyCables");
        case CurveSourceType::AircraftStrut: return QStringLiteral("aircraftStruts");
        default: break;
        }
        static const char* collections[]{"markers","bodies","joints","drives","couplings","sensors","controllers",
            "springs","softStops","tensionCables","vectorForces","scalarForces","scalarTorques",
            "threePointForces","threePointTorques","autoFlexBodies"};
        const int index=static_cast<int>(type);
        return index>=0&&index<16?QString::fromLatin1(collections[index]):QString{};
    }

    QString mMotionCurveRequest::nameForVariable(CurveVariable variable) {
        static const char* names[]{"Position","Velocity","Acceleration","Rotation","AngularVelocity","AngularAcceleration",
            "Displacement","PotentialEnergy","ReactionForce","ReactionTorque","ActuationForce","ActuationTorque",
            "ImposedValue","ImposedSpeed","ImposedAcc","SensorValue","PidTarget","PidFeedback","PidError","PidOutput","KineticEnergy"};
        const int index=static_cast<int>(variable);
        return index>=0&&index<21?QString::fromLatin1(names[index]):QString{};
    }

    CurveVariable mMotionCurveRequest::variableFromName(const QString& name) {
        for(int i=0;i<21;++i)if(name==nameForVariable(static_cast<CurveVariable>(i)))return static_cast<CurveVariable>(i);
        return CurveVariable::NativeChannel;
    }

    QString mMotionCurveRequest::getDefaultName() const {
        if(isNativeChannel())return QStringLiteral("%1 · %2").arg(m_sourceName,
            m_nativeVariableLabel.isEmpty()?m_nativeVariable:m_nativeVariableLabel);
        // 工程存档及 CSV 仍沿用原有默认列名。图例和参数栏分别取中文物理量、分量及实算单位。
        QString varLabel = getVariableLabel();
        switch(m_variable) {
        case CurveVariable::PotentialEnergy: varLabel="Energy"; break;
        case CurveVariable::KineticEnergy: varLabel="KineticEnergy"; break;
        case CurveVariable::ReactionForce: varLabel="ReactForce"; break;
        case CurveVariable::ReactionTorque: varLabel="ReactTorque"; break;
        case CurveVariable::ActuationForce: varLabel="ActForce"; break;
        case CurveVariable::ActuationTorque: varLabel="ActTorque"; break;
        case CurveVariable::ImposedValue: varLabel="ImposedPos"; break;
        case CurveVariable::ImposedSpeed: varLabel="ImposedVel"; break;
        case CurveVariable::ImposedAcc: varLabel="ImposedAcc"; break;
        default: break;
        }
        QString compLabel = (m_sourceType == CurveSourceType::Sensor
            || m_sourceType == CurveSourceType::Controller) ? "" :
            (m_component==CurveComponent::Magnitude?QStringLiteral("Mag"):getComponentLabel());
        return QString("%1_%2_%3").arg(m_sourceName).arg(varLabel).arg(compLabel);
    }

    QString mMotionCurveRequest::getVariableLabel() const {
        if(isNativeChannel())return m_nativeVariableLabel.isEmpty()?m_nativeVariable:m_nativeVariableLabel;
        const auto key=nameForVariable(m_variable);
        const auto label=MxMotionUi::kinematicLabel(collectionForSource(m_sourceType),key);
        if(!label.isEmpty())return label;
        switch (m_variable) {
        case CurveVariable::Position: case CurveVariable::Velocity: case CurveVariable::Acceleration:
        case CurveVariable::Rotation: case CurveVariable::AngularVelocity: case CurveVariable::AngularAcceleration:
        case CurveVariable::Displacement: return MxMotionUi::resultVariableNames().value(key,key);
        case CurveVariable::PotentialEnergy: return "势能";
        case CurveVariable::KineticEnergy: return "动能";
        case CurveVariable::ReactionForce: return "反力";
        case CurveVariable::ReactionTorque: return "反力矩";
        case CurveVariable::ActuationForce: return "驱动力";
        case CurveVariable::ActuationTorque: return "驱动力矩";
        case CurveVariable::ImposedValue: return "给定位移";
        case CurveVariable::ImposedSpeed: return "给定速度";
        case CurveVariable::ImposedAcc: return "给定加速度";
        case CurveVariable::SensorValue: return "传感器值";
        case CurveVariable::PidTarget: return "目标值";
        case CurveVariable::PidFeedback: return "反馈值";
        case CurveVariable::PidError: return "误差";
        case CurveVariable::PidOutput: return "输出";
        default: return "Unknown";
        }
    }

    QString mMotionCurveRequest::getComponentLabel() const {
        switch (m_component) {
        case CurveComponent::X: return "X";
        case CurveComponent::Y: return "Y";
        case CurveComponent::Z: return "Z";
        case CurveComponent::Magnitude: return "模值";
        default: return "";
        }
    }

    QString mMotionCurveRequest::getFullLabel() const {
        return m_requestName.isEmpty() ? getDefaultName() : m_requestName;
    }

}
