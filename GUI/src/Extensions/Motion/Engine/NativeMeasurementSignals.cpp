#include "NativeActuatorAxis.h"
#include "NativeJointFriction.h"
#include "NativeMeasurementSignals.h"
#include "NativeFlexContact.h"
#include "NativeBodyLoads.h"
#include "NativeMeasurements.h"
#include "NativePhysicalInput.h"
#include "motion/functions/Function_Expr.h"
#include <QRegularExpression>

namespace MotionOcc {
namespace {
using Q=motion::measure::Quantity;
struct OutputField {
    QString variable, title, unit;
    using Read=double(*)(const NativeMotionSystem&,int,double,size_t);
    Read read;
};
using FieldList=QVector<OutputField>;
struct Group {
    QString kind,prefix,title;
    FieldList fields;
};
template<class T>
const T& atFrame(const std::vector<T>& v,double time,size_t index) {
    if(index==SIZE_MAX && !v.empty()) index=v.size()-1;
    if(index>=v.size() || std::abs(v[index].time-time)>1e-8*std::max(1.,std::abs(time)))
        throw std::runtime_error("机电液测量没有对应时刻的有效样本。");
    return v[index];
}
const QVector<Group>& groups() {
    // 每项成员取值和工程结果使用相同单位。所有历史在物理步完成后只读。
    static const QVector<Group> all={
        {"springs","SP","弹簧",{}},{"softStops","ST","缓冲限位",{}},{"tensionCables","TC","拉索",{}},
        {"scalarForces","SF","标量力",{}},{"scalarTorques","SM","标量力矩",{}},
        {"threePointForces","TF","三点力",{}},{"threePointTorques","TM","三点力矩",{}},
        {"vectorForces","VF","矢量载荷",{}},
        {"couplings","CP","耦合副",{}},{"bodyDrives","BD","独立体驱动",{}},
        {"contacts","CT","接触",{
            {"NormalForce","法向力 · 区间峰值","N",nullptr},
            {"FrictionForce","切向摩擦力 · 区间峰值","N",nullptr},
            {"Penetration","最大穿透深度","mm",nullptr}
        }},
        {"hydraulicCylinders","HC","液压缸",{
            {"PressureA","A腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).pressureA;}},
            {"PressureB","B腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).pressureB;}},
            {"Force","推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).forceN;}},
            {"Stroke","绝对行程","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).strokeMm;}},
            {"StrokeChange","相对初始伸出量","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.hydraulicCylinders.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).strokeChangeMm; }},
            {"AxisDisplacement","沿副轴位移","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.hydraulicCylinders.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisDisplacementMm; }},
            {"AxisVelocity","沿副轴速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.hydraulicCylinders.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisVelocityMmS; }},
            {"AxisForce","沿副轴推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.hydraulicCylinders.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisForceN; }},
            {"Velocity","速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).velocityMmS;}},
            {"FlowA","A口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).flowALpm;}},
            {"FlowB","B口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).flowBLpm;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).command;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).mechPowerW;}},
            {"FluidPower","液压功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCylinders.at(i)->history,t,f).fluidPowerW;}},
        }},
        {"hydraulicMotors","HM","液压马达",{
            {"PressureA","A腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).pressureA;}},
            {"PressureB","B腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).pressureB;}},
            {"Torque","力矩","N·mm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).torqueNmm;}},
            {"Angle","转角","°",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).angleDeg;}},
            {"Speed","转速","rpm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).speedRpm;}},
            {"FlowA","A口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).flowALpm;}},
            {"FlowB","B口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).flowBLpm;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).command;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).mechPowerW;}},
            {"FluidPower","液压功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicMotors.at(i)->history,t,f).fluidPowerW;}},
        }},
        {"electricMotors","EM","电机",{
            {"Current","电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).currentA;}},
            {"Voltage","电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).voltageV;}},
            {"BackEmf","反电动势","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).backEmfV;}},
            {"Torque","力矩","N·mm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).torqueNmm;}},
            {"Angle","转角","°",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).angleDeg;}},
            {"Speed","转速","rpm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).speedRpm;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).command;}},
            {"ElectricalPower","电功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).elecPowerW;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).mechPowerW;}},
            {"CopperLoss","铜损","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricMotors.at(i)->history,t,f).copperLossW;}},
        }},
        {"hydraulicNodes","HN","液压节点",{
            {"Pressure","压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->nodeHistories.at(i),t,f).pressureMPa;}},
            {"NetFlow","净流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->nodeHistories.at(i),t,f).netFlowLpm;}},
        }},
        {"hydraulicComponents","HP","液压元件",{
            {"Flow","流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).flowLpm;}},
            {"GasPressure","气压","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).gasPressureMPa;}},
            {"GasVolume","气体容积","L",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).gasVolumeL;}},
            {"OilVolume","油液体积","L",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).oilVolumeL;}},
            {"DeltaPressure","压差","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).deltaPressureMPa;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).powerW;}},
            {"SpoolPosition","阀芯位置","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).spoolPosition;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).command;}},
            {"FlowA","A口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).flowALpm;}},
            {"FlowB","B口流量","L/min",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.hydraulicCircuit->componentHistories.at(i),t,f).flowBLpm;}},
        }},
        {"ehaActuators","EHA","电液作动器",{
            {"Stroke","绝对行程","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).strokeMm;}},
            {"StrokeChange","相对初始伸出量","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.ehaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).strokeChangeMm; }},
            {"AxisDisplacement","沿副轴位移","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.ehaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisDisplacementMm; }},
            {"AxisVelocity","沿副轴速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.ehaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisVelocityMmS; }},
            {"AxisForce","沿副轴推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.ehaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisForceN; }},
            {"Velocity","速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).velocityMmS;}},
            {"Force","推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).forceN;}},
            {"PressureA","A腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).pressureA;}},
            {"PressureB","B腔压力","MPa",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).pressureB;}},
            {"PumpSpeed","泵转速","rpm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).pumpSpeedRpm;}},
            {"Current","电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).currentA;}},
            {"Voltage","电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).voltageV;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).command;}},
            {"ElectricalPower","电功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).elecPowerW;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.ehaActuators.at(i)->history,t,f).mechPowerW;}},
        }},
        {"emaActuators","EMA","机电作动器",{
            {"Stroke","绝对行程","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).strokeMm;}},
            {"StrokeChange","相对初始伸出量","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.emaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).strokeChangeMm; }},
            {"AxisDisplacement","沿副轴位移","mm",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.emaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisDisplacementMm; }},
            {"AxisVelocity","沿副轴速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.emaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisVelocityMmS; }},
            {"AxisForce","沿副轴推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){const auto& rt=*s.emaActuators.at(i);return actuatorAxisValues(rt.definition,atFrame(rt.history,t,f)).axisForceN; }},
            {"Velocity","速度","mm/s",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).velocityMmS;}},
            {"Force","推力","N",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).forceN;}},
            {"MotorSpeed","电机转速","rpm",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).motorSpeedRpm;}},
            {"Current","电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).currentA;}},
            {"Voltage","电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).voltageV;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).command;}},
            {"ElectricalPower","电功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).elecPowerW;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.emaActuators.at(i)->history,t,f).mechPowerW;}},
        }},
        {"powerSupplies","PS","电源",{
            {"BusVoltage","母线电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).busVoltageV;}},
            {"SourceCurrent","电源电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).sourceCurrentA;}},
            {"LoadCurrent","负载电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).loadCurrentA;}},
            {"ChopperCurrent","斩波电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).chopperCurrentA;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).powerW;}},
            {"StoredEnergy","储能","J",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->supplyHistories.at(i),t,f).storedEnergyJ;}},
        }},
        {"inverters","INV","逆变器",{
            {"BusVoltage","母线电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).busVoltageV;}},
            {"OutputVoltage","输出电压","V",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).outputVoltageV;}},
            {"PhaseCurrent","相电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).phaseCurrentA;}},
            {"DcCurrent","直流电流","A",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).dcCurrentA;}},
            {"ModulationIndex","调制比","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).modulationIndex;}},
            {"Power","功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).outputPowerW;}},
            {"LossPower","损耗功率","W",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).lossW;}},
            {"ControlSignal","控制量","",[](const NativeMotionSystem& s,int i,double t,size_t f){return atFrame(s.electricDrive->inverterHistories.at(i),t,f).command;}},
        }},
    };
    return all;
}
bool supports(const QString& kind,const QJsonObject& row,const QString& var) {
    if((kind=="hydraulicCylinders" || kind=="ehaActuators" || kind=="emaActuators") && var.startsWith("Axis"))
        return row["mountMode"]=="Joint";
    if(kind!="hydraulicComponents") return true;
    const auto type=row.value("componentType").toString();
    if(type=="PortConnection") return false;
    if(var=="Flow") return true;
    if(var=="FlowA" || var=="FlowB") return type=="DirectionalValve" || type=="ServoValve";
    return (type=="Accumulator")==(var=="GasPressure" || var=="GasVolume" || var=="OilVolume");
}
QString outputType(const QString& kind,const QJsonObject& row) {
    if(kind=="springs") return row.value("springType")=="Torsional"?"TORSION_SPRING":"SPRING";
    if(kind=="vectorForces" && row["loadType"]=="Aerodynamic") return {};
    if(kind=="vectorForces") return row.value("loadType")=="Bushing"?"":row.value("loadType")=="Torque"?"TORQUE":"FORCE";
    static const QMap<QString,QString> types={{"tensionCables","TENSION_CABLE"},{"softStops","SOFT_STOP"},
        {"scalarForces","SCALAR_FORCE"},{"scalarTorques","SCALAR_TORQUE"},
        {"threePointForces","THREE_POINT_FORCE"},{"threePointTorques","THREE_POINT_TORQUE"}};
    return types.value(kind);
}
struct LoadField {
    QString variable,title; Q quantity;
};
QVector<LoadField> loadFields(const QString& kind,const QJsonObject& row,const QString& type) {
    if(kind=="couplings") return {
        {"ReactionForce","约束反力 · 全局",Q::JointForce},
        {"ReactionTorque","约束反力矩 · 全局",Q::JointTorque}};
    if(kind=="bodyDrives") {
        QVector<LoadField> fields{
            {"ActuationForce","作用于驱动体的力",Q::DriveForce},
            {"ActuationTorque","作用于驱动体的力矩",Q::DriveTorque},
            {"ReactionForce","约束反力",Q::DriveReactionForce},
            {"ReactionTorque","约束反力矩",Q::DriveReactionTorque}};
        const auto mode=row.value("bodyDriveMode").toString();
        if(mode!="Pose") {
            if(!mode.endsWith("Speed")) fields.append(LoadField{"ImposedValue","规定位移",Q::DriveInput});
            fields.append(LoadField{"ImposedSpeed","规定速度",Q::DriveSpeed});
            fields.append(LoadField{"ImposedAcc","规定加速度",Q::DriveAcceleration});
        }
        return fields;
    }
    if(type.isEmpty()) return {};
    bool torsion=type=="TORSION_SPRING";
    bool torque=torsion || type.contains("TORQUE");
    bool single=type=="FORCE" || type=="TORQUE";
    QVector<LoadField> out={{"Magnitude",torque?"力矩模值":"力模值",Q::LoadMagnitude}};
    if(!single) out.append(LoadField{"SignedForce",torque?"有符号力矩":"有符号力",Q::LoadSigned});
    if(!torque) out.append(LoadField{"ForceI","I 端力",Q::LoadForceI});
    out.append(LoadField{"TorqueI","I 端力矩",Q::LoadTorqueI});
    if(!single) {
        if(!torque) out.append(LoadField{"ForceJ","J 端力",Q::LoadForceJ});
        out.append(LoadField{"TorqueJ","J 端力矩",Q::LoadTorqueJ});
    }
    if(type=="SPRING" || torsion || type=="SOFT_STOP" || type=="TENSION_CABLE") {
        out.append(LoadField{"Coordinate",torsion?"转角":"长度",Q::LoadCoordinate});
        out.append(LoadField{"Deformation",torsion?"扭转变形":"变形量",Q::LoadDeformation});
        out.append(LoadField{"Speed",torsion?"角速度":"伸缩速度",Q::LoadRate});
    }
    return out;
}
[[noreturn]] void missingOutput(const QString& kind,int id,const QString& variable) {
    throw std::invalid_argument(QString("测量来源缺失、停用或不支持该变量（%1 #%2 · %3）").arg(kind).arg(id).arg(variable).toStdString());
}
}

NativeMeasure outputMeasure(const NativeMotionDocument& doc,const QString& kind,int id,const QString& var) {
    const auto row=doc.entity(kind,id);
    if (kind=="joints") {
        const auto issue=jointFrictionIssue(row,var);
        if (!issue.isEmpty()) throw std::invalid_argument(issue.toStdString());
    }
    if (row.isEmpty() || kind=="joints" || (kind=="vectorForces" && row["loadType"]=="Aerodynamic")) for (const auto& field:kind=="joints"?jointFrictionSignals(doc):bodyLoadSignals(doc)) {
        if (field.kind==kind && field.id==id && field.variable==var) {
            NativeMeasure s;
            s.kind=kind; s.variable=var; s.source=id;
            s.outputKey=(kind+"."+QString::number(id)+"."+var).toStdString();
            s.outputUnit=field.unit.toStdString();
            s.quantity=Q::ScalarChannel;
            return s;
        }
    }
    if(row.isEmpty() || !row.value("enabled").toBool(true)) missingOutput(kind,id,var);
    NativeMeasure spec;
    spec.kind=kind; spec.variable=var; spec.source=id;
    const auto type=outputType(kind,row);
    for(const auto& f:loadFields(kind,row,type)) if(f.variable==var) {
        spec.quantity=f.quantity;
        if(kind=="couplings") spec.outputKey="CP_"+std::to_string(id);
        else if(kind=="bodyDrives") {
            spec.outputKey="BD_"+std::to_string(id);
            const auto mode=row.value("bodyDriveMode").toString();
            spec.rotational=mode.startsWith("Rotation");
            // 单轴的原始记录给参考侧受力，六自由度给驱动体受力，与运动结果统一。
            spec.reverseEffort=mode!="Pose" && (f.quantity==Q::DriveForce || f.quantity==Q::DriveTorque);
        } else {
            spec.outputKey=type.toStdString()+":"+std::to_string(id);
            spec.rotational=type=="TORSION_SPRING" || type.contains("TORQUE");
        }
        return spec;
    }
    for(const auto& g:groups()) if(g.kind==kind) for(const auto& field:g.fields)
        if(field.variable==var && supports(kind,row,var)) {
            spec.outputKey=(kind+"."+QString::number(id)+"."+var).toStdString();
            spec.outputUnit=(var=="ControlSignal"?nativeCommandUnit(kind,row,doc):field.unit).toStdString();
            spec.quantity=Q::ScalarChannel;
            return spec;
        }
    missingOutput(kind,id,var);
}

QVector<NativeSignal> nativeSignalVariables(const NativeMotionDocument& doc) {
    QVector<NativeSignal> vars;
    for(const auto& g:groups()) for(const auto& o:doc.collection(g.kind)) {
        auto row=o.toObject();
        if(!row.value("enabled").toBool(true)) continue;
        int id=row.value("id").toInt(-1);
        const auto name=row.value("name").toString(g.title+QString::number(id));
        auto add=[&](const QString& var,const QString& title,const QString& unit,bool vector) {
            vars.push_back({g.kind,id,g.prefix+QString::number(id)+"_"+var,name,title,var,unit,g.title,vector});
        };
        const auto type=outputType(g.kind,row);
        for(const auto& f:loadFields(g.kind,row,type)) {
            NativeMeasure spec;spec.quantity=f.quantity;
            spec.rotational=type=="TORSION_SPRING" || type.contains("TORQUE") ||
                (g.kind=="bodyDrives" && row.value("bodyDriveMode").toString().startsWith("Rotation"));
            add(f.variable,f.title,nativeMeasureUnit(spec),motion::measure::isVector(f.quantity));
        }
        const bool surface=g.kind=="contacts" && isFlexContact(doc,row);
        for(const auto& f:g.fields) if(supports(g.kind,row,f.variable)) {
            QString title=f.title;
            if (surface && f.variable=="NormalForce") title=QStringLiteral("法向力总和 · 瞬时值");
            if (surface && f.variable=="FrictionForce") title=QStringLiteral("摩擦力大小之和 · 瞬时值");
            add(f.variable,title,f.variable=="ControlSignal"?nativeCommandUnit(g.kind,row,doc):f.unit,false);
        }
    }
    vars+=bodyLoadSignals(doc);
    vars+=jointFrictionSignals(doc);
    return vars;
}

QString controlFunctionIssue(const NativeMotionDocument& model,const QJsonObject& row) {
    if(row.value("inputType")=="CustomCurve") {
        const auto points=row.value("curvePoints").toArray();
        if(points.size()<2) return "目标曲线至少需要两个采样点。";
        const QString unit=row.value("outputUnit").toString().trimmed();
        double factor=1.;
        if(!unit.isEmpty() && !convertPhysicalValue(1.,unit,unit,factor)) return "请核对目标曲线单位。";
        double previous=0;
        for(int i=0;i<points.size();++i) {
            const auto pair=points.at(i).toArray();
            if(pair.size()!=2 || !pair.at(0).isDouble() || !pair.at(1).isDouble() ||
               !std::isfinite(pair.at(0).toDouble()) || !std::isfinite(pair.at(1).toDouble()) ||
               (i && pair.at(0).toDouble()<=previous))
                return QString("目标曲线第 %1 行应包含递增时间和有效目标值。").arg(i+1);
            previous=pair.at(0).toDouble();
        }
        return {};
    }
    if(row.value("inputType")!="Expression") return {};
    const auto expr=row.value("expression").toString().trimmed();
    const auto unit=row.value("outputUnit").toString().trimmed();
    if(expr.isEmpty()) return "请填写控制输入的目标函数。";
    double factor=1.;
    if(unit.isEmpty() || !convertPhysicalValue(1.,unit,unit,factor)) return "请为目标函数指定有效输出单位。";
    if(row.value("timeStart").toDouble()>row.value("timeEnd").toDouble(1.)) return "控制输入结束时间早于开始时间。";
    if(usesPhysicalInput(expr)) {
        QString error;
        if(!checkPhysicalInput(expr,unit,model,&error,nullptr,false)) return error;
    } else {
        static const QRegularExpression state(R"(\b(?:x|v)\b)",QRegularExpression::CaseInsensitiveOption);
        if(state.match(expr).hasMatch() || !motion::MotionFunction_Expr(expr.toStdString()).IsValid())
            return "请检查时间函数。目标指令只能使用时间、常量和全局参数。";
    }
    return {};
}

QString feedbackIssue(const NativeMotionDocument& doc,const QJsonObject& row) {
    if(row.isEmpty() || !row.value("enabled").toBool(true)) return "请选择已启用的反馈测量。";
    try {
        const auto spec=nativeMeasure(row,&doc);
        if(!spec.expression.isEmpty()) {
            physicalSensorProgram(doc,spec,{});
            QString error;
            if(!checkPhysicalInput(spec.expression,nativeMeasureUnit(spec),doc,&error))
                return "该组合测量无法用于当前步反馈。"+error.remove("，可使用 prev 指定初值。");
            return {};
        }
        if(motion::measure::availability(spec.quantity)==motion::measure::Availability::Recorded)
            return "该量在本步完成后才可用，请选择求解中可读取的标量测量。";
        if(motion::measure::isVector(spec.quantity)) {
            if(row.value("componentMode")=="All") return "反馈需要标量，请选择 X、Y、Z 或模值。";
            nativeComponent(spec,row.value("componentMode").toString("Magnitude"));
        }
    } catch(const std::exception& error) {return measurementDiagnostic(error);}
    return {};
}

QString signalIssue(const NativeMotionDocument& doc,const QJsonObject& row) {
    try {
        auto spec=nativeMeasure(row,&doc);
        if(!spec.expression.isEmpty()) physicalSensorProgram(doc,spec,{});
        return {};
    } catch(const std::exception& e) {return measurementDiagnostic(e);}
}

motion::measure::View recordedView(const NativeMotionSystem& sys,double time,size_t index) {
    auto view=motion::measure::accepted(sys,time);
    view.scalar=[&sys,time,index,other=view.scalar](const std::string& key,const std::string& unit) {
        const auto p=QString::fromStdString(key).split('.');
        if(p.size()!=3) return other(key,unit);
        // 柔性接触按接受帧记录瞬时量。数值测量沿用接触力、摩擦力和压入的已有工程单位。
        if (p[0]=="contacts") {
            const bool force=p[2]=="NormalForce" || p[2]=="FrictionForce";
            if (force || p[2]=="Penetration") {
                if (const auto* h=sys.FindChannelResult(key+(force?"_mN":"_mm"))) {
                    const auto f=index==SIZE_MAX && !h->data.empty()?h->data.size()-1:index;
                    if (unit!=(force?"N":"mm") || h->unit!=(force?"mN":"mm") || f>=h->data.size() ||
                        std::abs(h->data[f].time-time)>1.e-10*std::max(1.,std::abs(time)))
                        throw std::runtime_error("柔性接触的测量单位或采样时刻不匹配。");
                    return h->data[f].value*(force?.001:1.);
                }
            }
        }
        if (const auto* history=sys.FindChannelResult(key)) {
            // 步后读数和延迟反馈按时间核对最新一帧，历史回放才使用明确的帧号。
            const auto frame=index==SIZE_MAX && !history->data.empty()?history->data.size()-1:index;
            if (history->unit!=unit || frame>=history->data.size() ||
                std::abs(history->data[frame].time-time)>1.e-10*std::max(1.,std::abs(time)))
                throw std::runtime_error("载荷测量通道的单位或时间不匹配。");
            return history->data[frame].value;
        }
        for(const auto& g:groups()) if(g.kind==p[0]) {
            if(((p[0]=="hydraulicNodes" || p[0]=="hydraulicComponents") && !sys.hydraulicCircuit)
               || ((p[0]=="powerSupplies" || p[0]=="inverters") && !sys.electricDrive)) missingOutput(p[0],p[1].toInt(),p[2]);
            for(const auto& f:g.fields) if(f.read && f.variable==p[2]) {
                const auto u=f.variable=="ControlSignal" && sys.sourceInput?
                    nativeCommandUnit(g.kind,sys.sourceInput->document.entity(g.kind,p[1].toInt()),sys.sourceInput->document):f.unit;
                if(u.toStdString()==unit) return f.read(sys,p[1].toInt(),time,index);
            }
            missingOutput(p[0],p[1].toInt(),p[2]);
        }
        return other(key,unit);
    };
    return view;
}

void acceptMeasurementInputs(NativeMotionSystem& sys,double time) {
    if(sys.acceptMeasurements.empty() || time==sys.lastMeasurementTime) return;
    for(auto& accept:sys.acceptMeasurements) accept(time);
    sys.lastMeasurementTime=time;
}
} // namespace MotionOcc
