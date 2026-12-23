#include "NativeActuatorAxis.h"
#include "NativeAircraftStruts.h"
#include "NativeJointFriction.h"
#include "NativeMeasurements.h"
#include "NativeMeasurementRecorder.h"
#include "NativePhysicalInput.h"
#include "NativeBodyLoads.h"
#include "NativeMotionCables.h"
#include "NativeMotionRuntime.h"

#include <QJsonArray>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <tuple>

namespace MotionOcc {
namespace {
constexpr double radToDeg=57.295779513082320876;
using Vec=motion::MotionVector<>;
Vec vec(const motion::MotionVec3& v){return Vec(v.x,v.y,v.z);}
Vector3d triple(const motion::MotionVec3& v,double scale=1){return {v.x*scale,v.y*scale,v.z*scale};}

Vector3d eulerDegrees(const motion::Quaternion& rotation)
{
    const double scale = std::max({std::abs(rotation.e0()), std::abs(rotation.e1()),
                                   std::abs(rotation.e2()), std::abs(rotation.e3())});
    if (!std::isfinite(rotation.e0()) || !std::isfinite(rotation.e1()) ||
        !std::isfinite(rotation.e2()) || !std::isfinite(rotation.e3())) {
        const double invalid = std::numeric_limits<double>::quiet_NaN();
        return {invalid, invalid, invalid};
    }
    // The engine leaves some result frames without orientation, such as
    // coupling ports. Preserve the original zero-angle channel for them.
    if (scale == 0) return {0, 0, 0};

    const double w = rotation.e0() / scale;
    const double x = rotation.e1() / scale;
    const double y = rotation.e2() / scale;
    const double z = rotation.e3() / scale;
    const double norm2 = w*w + x*x + y*y + z*z;
    const double yawSin = 2 * (x*z + y*w);
    const double yawCos = norm2 - 2 * (x*x + y*y);
    const double pitchCos = std::hypot(yawSin, yawCos);

    // Keep Qt's Z-X-Y rotation order and [pitch, yaw, roll] output. Using
    // atan2 for pitch avoids asin's domain boundary at a 90-degree pitch.
    const double pitch = std::atan2(2 * (x*w - y*z), pitchCos);
    const double gimbalTolerance = std::sqrt(std::numeric_limits<double>::epsilon());
    if (pitchCos <= gimbalTolerance * norm2) {
        // At gimbal lock, absorb the remaining rotation into yaw with roll zero.
        const double yaw = std::atan2(2 * (y*w - x*z), norm2 - 2 * (y*y + z*z));
        return {pitch * radToDeg, yaw * radToDeg, 0.0};
    }
    const double yaw = std::atan2(yawSin, yawCos);
    const double roll = std::atan2(2 * (x*y + z*w), norm2 - 2 * (x*x + z*z));
    return {pitch * radToDeg, yaw * radToDeg, roll * radToDeg};
}

const std::array<QString,7>& kinematicNames(bool second)
{
    static const std::array<QString,7> first{
        QStringLiteral("Position"),QStringLiteral("Displacement"),QStringLiteral("Velocity"),QStringLiteral("Acceleration"),
        QStringLiteral("Rotation"),QStringLiteral("AngularVelocity"),QStringLiteral("AngularAcceleration")};
    static const std::array<QString,7> secondNames{
        QStringLiteral("PositionJ"),QStringLiteral("DisplacementJ"),QStringLiteral("VelocityJ"),QStringLiteral("AccelerationJ"),
        QStringLiteral("RotationJ"),QStringLiteral("AngularVelocityJ"),QStringLiteral("AngularAccelerationJ")};
    return second?secondNames:first;
}

// 实时读数与完整结果共用分量、单位和欧拉角换算。按原顺序写出，兼容历史归档。
template<class Accept>
void visitKinematics(const motion::state_kinematic& state,bool second,Accept accept)
{
    const auto& names=kinematicNames(second);
    accept(names[0],QStringLiteral("mm"),triple(state.pos));
    accept(names[1],QStringLiteral("mm"),triple(state.dpos));
    accept(names[2],QStringLiteral("mm/s"),triple(state.vel));
    accept(names[3],QStringLiteral("mm/s²"),triple(state.acc));
    accept(names[4],QStringLiteral("°"),eulerDegrees(state.rpos));
    accept(names[5],QStringLiteral("°/s"),triple(state.rvel,radToDeg));
    accept(names[6],QStringLiteral("°/s²"),triple(state.racc,radToDeg));
}

class Channels {
public:
    Channels(RigidResult& result,std::size_t frameCount):result(result),frameCount(frameCount){}

    void beginFrame(){nextIndex=0;}
    void endFrames(){nextIndex=unordered;}

    template<class Values>
    void add(const QString& source,int id,const QString& variable,const QString& unit,const Values& v)
    {
        if(v.empty())throw std::runtime_error("结果通道不能有零个分量。");
        for(double x:v)if(!std::isfinite(x))throw std::runtime_error(QStringLiteral("%1 %2 的 %3 出现非有限值。").arg(source).arg(id).arg(variable).toStdString());
        auto& channel=channelFor(source,id,variable,unit,v.size());
        if(channel.components!=(int)v.size())throw std::runtime_error("结果通道分量数在求解中变化。");
        channel.values.insert(channel.values.end(),v.begin(),v.end());
    }
    void scalar(const QString& source,int id,const QString& variable,const QString& unit,double value)
    {
        add(source,id,variable,unit,std::array<double,1>{value});
    }
    void kinematic(const QString& source,int id,const motion::state_kinematic& state,bool secondJointFrame=false)
    {
        visitKinematics(state,secondJointFrame,[&](const QString& field,const QString& unit,const Vector3d& values) {
            add(source,id,field,unit,values);
        });
    }
    void validate()const
    {
        for(const auto& channel:result.channels)if(channel.values.size()!=result.frames.size()*channel.components)
            throw std::runtime_error(QStringLiteral("结果通道 %1/%2/%3 没有覆盖每个输出帧。").arg(channel.sourceType).arg(channel.sourceId).arg(channel.variable).toStdString());
    }
private:
    ResultChannel& channelFor(const QString& source,int id,const QString& variable,const QString& unit,std::size_t components)
    {
        // 常规帧按首帧建立的通道顺序写入。遇到可选数据时仍按原键定位。
        if(nextIndex<result.channels.size()){
            auto& channel=result.channels[nextIndex];
            if(channel.sourceId==id&&channel.sourceType==source&&channel.variable==variable){
                ++nextIndex;
                return channel;
            }
        }
        nextIndex=unordered;
        const auto key=std::make_tuple(source,id,variable);
        const auto found=indices.find(key);
        std::size_t index;
        if(found==indices.end()){
            index=result.channels.size();indices.emplace(key,index);
            ResultChannel channel;
            channel.sourceType=source;channel.sourceId=id;channel.variable=variable;channel.unit=unit;
            channel.components=static_cast<int>(components);
            if(frameCount<=channel.values.max_size()/components)channel.values.reserve(frameCount*components);
            result.channels.push_back(std::move(channel));
        }else index=found->second;
        return result.channels[index];
    }
    static constexpr std::size_t unordered=std::numeric_limits<std::size_t>::max();
    RigidResult& result;
    const std::size_t frameCount;
    std::size_t nextIndex=unordered;
    std::map<std::tuple<QString,int,QString>,std::size_t> indices;
};

template<class History>
const auto& sample(const History& h,std::size_t index,double time)
{
    if(index>=h.data.size()||std::abs(h.data[index].time-time)>1e-8*std::max(1.0,std::abs(time)))
        throw std::runtime_error("引擎结果通道时间轴不一致；没有按帧号拼接不同时刻的数据。");
    return h.data[index];
}

}

bool NativeMeasurementRecorder::trackKinematic(const QString& source,int id,const QString& field)
{
    const bool joint=source=="joints" || source=="couplings";
    if(!joint && source!="bodies" && source!="markers" && source!="drives" && source!="bodyDrives")return false;
    const auto& fields=kinematicNames(joint && field.endsWith('J'));
    if(std::find(fields.begin(),fields.end(),field)==fields.end())return false;
    motionFields[{source,id}].insert(field);
    return true;
}

void NativeMeasurementRecorder::appendKinematics(const NativeMotionSystem& system,MeasurementFrame& frame,bool anchors) const
{
    for(const auto& selection:motionFields) {
        const auto& source=selection.first.first;
        const int id=selection.first.second;
        const auto& fields=selection.second;
        auto capture=[&](const motion::state_kinematic& state,bool second=false) {
            visitKinematics(state,second,[&](const QString& field,const QString& unit,const Vector3d& values) {
                if(!fields.contains(field) && !(anchors && field==kinematicNames(second).front()))return;
                if(!std::all_of(values.begin(),values.end(),[](double x){return std::isfinite(x);}))return;
                frame.readings.push_back({source,id,field,unit,3,{values[0],values[1],values[2]}});
            });
        };
        // 仅按完整键匹配本帧。不同类型允许复用整数编号，缺少记录时不替换为其他对象。
        auto read=[&](const auto& histories,const std::string& key,auto accept) {
            const auto it=histories.find(key);
            if(it==histories.end() || it->second.data.empty())return;
            const auto& latest=it->second.data.back();
            if(std::isfinite(latest.time) && std::abs(latest.time-frame.time)<=1.e-10*std::max(1.,std::abs(frame.time)))
                accept(latest);
        };
        const auto name=std::to_string(id);
        if(source=="bodies")read(system.body_results,name,[&](const auto& value){capture(value.cm);});
        else if(source=="markers")read(system.marker_results,"UM_"+name,[&](const auto& value){capture(value.kinematic);});
        else if(source=="drives" || source=="bodyDrives")
            read(system.motion_results,source=="bodyDrives"?"BD_"+name:name,[&](const auto& value){capture(value.abscoord);});
        else read(system.joint_results,source=="couplings"?"CP_"+name:name,[&](const auto& value){
            capture(value.node_I);
            capture(value.node_J,true);
        });
    }
}

void extractNativeResults(const NativeMotionInput& input,const NativeMotionSystem& system,
                          const std::vector<NativeFlexRuntime>& flex,RigidResult& result,
                          size_t acceptedCount,std::vector<ResultChannel>& observations)
{
    result.scenarioId=input.scenario.id;
    if(system.body_results.empty())throw std::runtime_error("引擎没有记录运动体结果。");
    const auto& timeline=system.body_results.begin()->second.data;
    if(!acceptedCount || acceptedCount>timeline.size()) throw std::runtime_error("有效测量和运动体结果时刻不一致。");
    Channels channels(result,acceptedCount);
    QMap<QPair<QString,int>,QString> commandUnits;
    const auto commandUnit=[&](const QString& kind,int id) {
        const auto key=qMakePair(kind,id);
        if(!commandUnits.contains(key)) commandUnits.insert(key,nativeCommandUnit(kind,input.document.entity(kind,id),input.document));
        return commandUnits.value(key);
    };
    result.frames.reserve(acceptedCount);

    struct BodyHistory { int id; const motion::body_history* history; };
    std::vector<BodyHistory> bodies;
    for(const auto& item:system.body_results){
        if(item.first=="ground")continue;
        bool numeric=false;
        const int id=QString::fromStdString(item.first).toInt(&numeric);
        if(numeric)bodies.push_back({id,&item.second});
    }

    struct MarkerHistory { int id; const motion::marker_history* history; };
    std::vector<MarkerHistory> markers;
    for(const auto& item:system.marker_results){
        if(item.first.rfind("UM_",0)==0)markers.push_back({std::stoi(item.first.substr(3)),&item.second});
    }

    struct JointHistory {
        int id;
        const motion::joint_history* history;
        QString source;
        bool coupling,rotational;
    };
    std::vector<JointHistory> joints;
    for(const auto& item:system.joint_results){
        const bool coupling=item.first.rfind("CP_",0)==0;
        bool numeric=false;
        const int id=QString::fromStdString(coupling?item.first.substr(3):item.first).toInt(&numeric);
        if(!numeric)continue;
        const auto type=coupling?QString{}:input.document.entity(QStringLiteral("joints"),id).value("jointType").toString();
        const bool rotational=type=="Revolute"||type=="Cylindrical"||type=="Screw";
        joints.push_back({id,&item.second,coupling?QStringLiteral("couplings"):QStringLiteral("joints"),coupling,rotational});
    }

    struct DriveHistory {
        int id;
        const motion::motion_history* history;
        const NativeEffortRuntime* effort;
        bool bodyDrive,pose,imposesPosition,angular;
        const motion::joint_history* joint=nullptr;
    };
    std::vector<DriveHistory> drives;
    for(const auto& item:system.motion_results){
        const auto name=QString::fromStdString(item.first);
        const bool bodyDrive=name.startsWith("BD_");
        bool numeric=false;
        const int id=(bodyDrive?name.mid(3):name).toInt(&numeric);
        if(!numeric)continue;
        if(bodyDrive){
            const auto mode=input.document.entity(QStringLiteral("bodyDrives"),id).value("bodyDriveMode").toString();
            drives.push_back({id,&item.second,nullptr,true,mode=="Pose",!mode.endsWith("Speed"),mode.startsWith("Rotation")});
        }else{
            const auto definition=input.document.entity(QStringLiteral("drives"),id);
            const bool angular=definition.value("motionType").toString()=="Rotation";
            const auto reference=system.joint_results.find(std::to_string(definition.value("targetJointId").toInt(-1)));
            const auto effort=system.effortMotors.find(id);
            drives.push_back({id,&item.second,effort==system.effortMotors.end()?nullptr:effort->second.get(),false,false,false,angular,
                reference==system.joint_results.end()?nullptr:&reference->second});
        }
    }

    const std::map<std::string,QString> forceCollections{{"SPRING","springs"},{"TORSION_SPRING","springs"},{"TENSION_CABLE","tensionCables"},{"SOFT_STOP","softStops"},{"SCALAR_FORCE","scalarForces"},{"SCALAR_TORQUE","scalarTorques"},{"THREE_POINT_FORCE","threePointForces"},{"THREE_POINT_TORQUE","threePointTorques"},{"FORCE","vectorForces"},{"TORQUE","vectorForces"},{"FIELD","matrixFields"}};
    struct ForceHistory {
        int id;
        const motion::force_element_history* history;
        QString source;
        bool torsion,torque;
    };
    std::vector<ForceHistory> forces;
    for(const auto& item:system.force_results){
        // 引擎同时记录轴向力元的通用弹簧历史。已安装的支柱只取专用通道，避免重复。
        const auto extra=system.extensions_map.find(item.second.id);
        if(extra!=system.extensions_map.end() && extra->second.type=="AIRCRAFT_OLEO")continue;
        if(item.second.id.rfind("HC_",0)==0 || item.second.id.rfind("HM_",0)==0
           || item.second.id.rfind("EM_",0)==0 || item.second.id.rfind("EHA_",0)==0 || item.second.id.rfind("EMA_",0)==0)continue;
        const auto collection=forceCollections.find(item.second.type);
        if(collection==forceCollections.end())throw std::runtime_error("未知引擎力元结果类型："+item.second.type);
        const bool torsion=item.second.type=="TORSION_SPRING";
        // 场力采用独立的文本前缀，重名的弹簧、力及场力不会争用同一段历史。
        const bool markerBush=item.second.type=="FIELD" && item.second.id.rfind("BUSHFIELD_",0)==0;
        const auto idText=markerBush?item.second.id.substr(10):
            item.second.type=="FIELD" && item.second.id.rfind("FIELD_",0)==0
            ?item.second.id.substr(6):item.second.id;
        forces.push_back({std::stoi(idText),&item.second,markerBush?QStringLiteral("vectorForces"):collection->second,torsion,torsion||item.second.type.find("TORQUE")!=std::string::npos});
    }

    const auto extraFields=bodyLoadSignals(input.document)+jointFrictionSignals(input.document);
    const auto oleo=aircraftStrutChannels(system,input.document);
    QVector<int> aeroIds;
    for(const auto& item:input.document.collection("vectorForces")) {
        const auto row=item.toObject();
        if(row.value("enabled").toBool(true) && row["loadType"]=="Aerodynamic") aeroIds.append(row["id"].toInt());
    }
    std::map<int,double> jointAngles;
    size_t sensorPosition=0;
    for(std::size_t fi=0;fi<acceptedCount;++fi){
        const double time=timeline[fi].time;
        if(!std::isfinite(time)||(fi&&time<=result.frames.back().seconds))throw std::runtime_error("结果时间轴不严格递增。");
        channels.beginFrame();
        RigidFrame frame;frame.seconds=time;
        frame.bodies.reserve(bodies.size());
        frame.joints.reserve(joints.size());
        for(const auto& item:bodies){
            const int id=item.id;
            const auto& value=sample(*item.history,fi,time);const auto& state=value.cm;
            BodyState body;body.bodyId=id;body.positionMm=triple(state.pos);body.velocityMmS=triple(state.vel);body.angularVelocityDegS=triple(state.rvel,radToDeg);
            body.rotation={state.rpos.e0(),state.rpos.e1(),state.rpos.e2(),state.rpos.e3()};frame.bodies.push_back(body);
            channels.kinematic(QStringLiteral("bodies"),id,state);channels.scalar(QStringLiteral("bodies"),id,QStringLiteral("PotentialEnergy"),QStringLiteral("J"),value.potential_energy*1e-6);channels.scalar(QStringLiteral("bodies"),id,QStringLiteral("KineticEnergy"),QStringLiteral("J"),value.kinetic_energy*1e-6);
        }
        for(const auto& item:markers)
            channels.kinematic(QStringLiteral("markers"),item.id,sample(*item.history,fi,time).kinematic);
        for(const auto& item:joints){
            const int id=item.id;
            const auto& source=item.source;
            const auto& value=sample(*item.history,fi,time);
            channels.kinematic(source,id,value.node_I);channels.kinematic(source,id,value.node_J,true);
            channels.add(source,id,QStringLiteral("ReactionForce"),QStringLiteral("N"),triple(value.reaction_force,.001));channels.add(source,id,QStringLiteral("ReactionTorque"),QStringLiteral("N·mm"),triple(value.reaction_torque,.001));
            if(!item.coupling){
                // 副参考系（局部 Z 轴沿运动副主轴 node_J.rpos）下作用在动作体 I 端（node_I）的约束反力与反力矩（含力臂平移项）
                const Vec fGlobalOnI = -vec(value.reaction_force) * .001;
                const Vec tGlobalOnI = -vec(value.reaction_torque) * .001
                                     + Vcross(vec(value.node_J.pos) - vec(value.node_I.pos), fGlobalOnI);
                const bool validJRot = (std::abs(value.node_J.rpos.e0()) + std::abs(value.node_J.rpos.e1())
                                      + std::abs(value.node_J.rpos.e2()) + std::abs(value.node_J.rpos.e3())) > 0.0;
                const Vec fJointOnI = validJRot ? value.node_J.rpos.RotateBack(fGlobalOnI) : fGlobalOnI;
                const Vec tJointOnI = validJRot ? value.node_J.rpos.RotateBack(tGlobalOnI) : tGlobalOnI;
                channels.add(source,id,QStringLiteral("JointReactionForce"),QStringLiteral("N"),Vector3d{fJointOnI.x(),fJointOnI.y(),fJointOnI.z()});
                channels.add(source,id,QStringLiteral("JointReactionTorque"),QStringLiteral("N·mm"),Vector3d{tJointOnI.x(),tJointOnI.y(),tJointOnI.z()});
                const bool rotational=item.rotational;
                const auto& a=value.node_I;const auto& b=value.node_J;
                JointState joint;joint.jointId=id;
                if(rotational){
                    const auto rel=b.rpos.GetConjugate()*a.rpos;
                    double angle=2*std::atan2(rel.e3(),rel.e0())*radToDeg;
                    const auto previous=jointAngles.find(id);if(previous!=jointAngles.end())angle+=360*std::floor((previous->second-angle)/360+.5);jointAngles[id]=angle;
                    joint.position=angle;joint.speed=b.rpos.RotateBack(vec(a.rvel)-vec(b.rvel)).z()*radToDeg;
                }else{
                    // 点线副在参考端局部 Y、Z 上约束，行程沿局部 X。
                    const auto delta=b.rpos.RotateBack(vec(a.pos)-vec(b.pos));
                    // 随动系内的坐标导数需扣除参考系转动引起的牵连速度。
                    const auto rate=b.rpos.RotateBack(vec(a.vel)-vec(b.vel)
                        - Vcross(vec(b.rvel),vec(a.pos)-vec(b.pos)));
                    const bool pointLine=item.history->type=="POINTLINE";
                    joint.position=pointLine?delta.x():delta.z();
                    joint.speed=pointLine?rate.x():rate.z();
                }
                frame.joints.push_back(joint);
                channels.scalar(source,id,QStringLiteral("Coordinate"),rotational?QStringLiteral("°"):QStringLiteral("mm"),joint.position);channels.scalar(source,id,QStringLiteral("Rate"),rotational?QStringLiteral("°/s"):QStringLiteral("mm/s"),joint.speed);
            }
        }
        for(const auto& item:drives){
            const int id=item.id;
            const bool angular=item.angular;
            const double scale=angular?radToDeg:1;
            if (item.bodyDrive) {
                const auto& output = sample(*item.history, fi, time);
                channels.kinematic(QStringLiteral("bodyDrives"), id, output.abscoord);
                if (!item.pose) {
                    if (item.imposesPosition)
                        channels.scalar(QStringLiteral("bodyDrives"), id, QStringLiteral("ImposedValue"), angular ? QStringLiteral("°") : QStringLiteral("mm"), output.imposed_value * scale);
                    channels.scalar(QStringLiteral("bodyDrives"), id, QStringLiteral("ImposedSpeed"), angular ? QStringLiteral("°/s") : QStringLiteral("mm/s"), output.imposed_speed * scale);
                    channels.scalar(QStringLiteral("bodyDrives"), id, QStringLiteral("ImposedAcc"), angular ? QStringLiteral("°/s²") : QStringLiteral("mm/s²"), output.imposed_acc * scale);
                }
                // 旧单轴马达历史保存的是参考侧反力；统一为作用在驱动体上的驱动力。
                const double actionScale = item.pose ? .001 : -.001;
                channels.add(QStringLiteral("bodyDrives"), id, QStringLiteral("ActuationForce"), QStringLiteral("N"), triple(output.actuation_force, actionScale));
                channels.add(QStringLiteral("bodyDrives"), id, QStringLiteral("ActuationTorque"), QStringLiteral("N·mm"), triple(output.actuation_torque, actionScale));
                channels.add(QStringLiteral("bodyDrives"), id, QStringLiteral("ReactionForce"), QStringLiteral("N"), triple(output.reaction_force, .001));
                channels.add(QStringLiteral("bodyDrives"), id, QStringLiteral("ReactionTorque"), QStringLiteral("N·mm"), triple(output.reaction_torque, .001));
                continue;
            }
            const auto& value=sample(*item.history,fi,time);
            const bool isEffort=item.effort!=nullptr;
            channels.kinematic(QStringLiteral("drives"),id,value.abscoord);
            channels.scalar(QStringLiteral("drives"),id,isEffort?QStringLiteral("Coordinate"):QStringLiteral("ImposedValue"),angular?QStringLiteral("°"):QStringLiteral("mm"),value.imposed_value*scale);
            channels.scalar(QStringLiteral("drives"),id,isEffort?QStringLiteral("Rate"):QStringLiteral("ImposedSpeed"),angular?QStringLiteral("°/s"):QStringLiteral("mm/s"),value.imposed_speed*scale);
            channels.scalar(QStringLiteral("drives"),id,isEffort?QStringLiteral("CoordinateAcceleration"):QStringLiteral("ImposedAcc"),angular?QStringLiteral("°/s²"):QStringLiteral("mm/s²"),value.imposed_acc*scale);
            if(isEffort){
                const auto& history=item.effort->history;
                if(fi>=history.size() || std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                    throw std::runtime_error("力/力矩执行器输出与结果时间轴不同步。");
                const auto& applied=history[fi];
                channels.scalar(QStringLiteral("drives"),id,QStringLiteral("EffortCommand"),angular?QStringLiteral("N·mm"):QStringLiteral("N"),applied.requested);
                channels.scalar(QStringLiteral("drives"),id,QStringLiteral("EffortApplied"),angular?QStringLiteral("N·mm"):QStringLiteral("N"),applied.applied);
                channels.scalar(QStringLiteral("drives"),id,QStringLiteral("MechanicalPower"),QStringLiteral("W"),applied.power);
                channels.scalar(QStringLiteral("drives"),id,QStringLiteral("EffortLimited"),QStringLiteral(""),applied.limited?1:0);
            }else if(item.joint){
                // 保留驱动矢量作用于基本端 J 的记录约定。机械输出取两端合功率，
                // 把 I 点速度移至 J 点后再与 J 端力配对。mN·mm/s 换算为 W。
                const auto& joint=sample(*item.joint,fi,time);
                const auto& a=joint.node_I;
                const auto& b=joint.node_J;
                const auto velocityAtJ=vec(a.vel)+Vcross(vec(a.rvel),vec(b.pos)-vec(a.pos));
                const auto power_W=(vec(value.actuation_force).Dot(vec(b.vel)-velocityAtJ)
                    +vec(value.actuation_torque).Dot(vec(b.rvel)-vec(a.rvel)))*1.e-6;
                channels.scalar(QStringLiteral("drives"),id,QStringLiteral("MechanicalPower"),QStringLiteral("W"),power_W);
            }
            channels.add(QStringLiteral("drives"),id,QStringLiteral("ActuationForce"),QStringLiteral("N"),triple(value.actuation_force,.001));channels.add(QStringLiteral("drives"),id,QStringLiteral("ActuationTorque"),QStringLiteral("N·mm"),triple(value.actuation_torque,.001));
            channels.add(QStringLiteral("drives"),id,QStringLiteral("ReactionForce"),QStringLiteral("N"),triple(value.reaction_force,.001));channels.add(QStringLiteral("drives"),id,QStringLiteral("ReactionTorque"),QStringLiteral("N·mm"),triple(value.reaction_torque,.001));
        }
        for(const auto& item:forces){
            const int id=item.id;
            const auto& value=sample(*item.history,fi,time);
            const auto& source=item.source;
            const bool torsion=item.torsion,torque=item.torque;
            const double scale=torsion?radToDeg:1;
            if(value.has_kinematics){channels.scalar(source,id,QStringLiteral("Coordinate"),torsion?QStringLiteral("°"):QStringLiteral("mm"),value.coordinate*scale);channels.scalar(source,id,QStringLiteral("Deformation"),torsion?QStringLiteral("°"):QStringLiteral("mm"),value.deformation*scale);channels.scalar(source,id,QStringLiteral("Speed"),torsion?QStringLiteral("°/s"):QStringLiteral("mm/s"),value.speed*scale);}
            channels.scalar(source,id,QStringLiteral("Magnitude"),torque?QStringLiteral("N·mm"):QStringLiteral("N"),value.magnitude*.001);channels.scalar(source,id,QStringLiteral("SignedForce"),torque?QStringLiteral("N·mm"):QStringLiteral("N"),value.signed_force*.001);
            channels.scalar(source,id,QStringLiteral("Engaged"),QStringLiteral(""),value.engaged?1:0);channels.scalar(source,id,QStringLiteral("Power"),QStringLiteral("W"),value.power*1e-6);
            if(value.has_elastic_energy)channels.scalar(source,id,QStringLiteral("ElasticEnergy"),QStringLiteral("J"),value.elastic_energy*1e-6);
            channels.add(source,id,QStringLiteral("PointI"),QStringLiteral("mm"),triple(value.point_I));channels.add(source,id,QStringLiteral("PointJ"),QStringLiteral("mm"),triple(value.point_J));
            channels.add(source,id,QStringLiteral("ForceI"),QStringLiteral("N"),triple(value.force_I,.001));channels.add(source,id,QStringLiteral("ForceJ"),QStringLiteral("N"),triple(value.force_J,.001));
            channels.add(source,id,QStringLiteral("TorqueI"),QStringLiteral("N·mm"),triple(value.torque_I,.001));channels.add(source,id,QStringLiteral("TorqueJ"),QStringLiteral("N·mm"),triple(value.torque_J,.001));
        }
        for (const auto& entry:oleo)
            channels.scalar("aircraftStruts",entry.id,entry.variable,entry.unit,
                            sample(*entry.history,fi,time).value*entry.factor);
        for (const auto& f:extraFields) {
            const auto key=(f.kind+"."+QString::number(f.id)+"."+f.variable).toStdString();
            const auto* history=system.FindChannelResult(key);
            if (!history || history->unit!=f.unit.toStdString()) throw std::runtime_error("缺少力学分量记录 "+key);
            channels.scalar(f.kind,f.id,f.variable,f.unit,sample(*history,fi,time).value);
        }
        for(int id:aeroIds) {
            // 保留三分量合成通道，视图与普通力元共用同一套真实矢量和作用点回放逻辑。
            auto field=[&](const std::string& name) {
                const auto* history=system.FindChannelResult("vectorForces."+std::to_string(id)+"."+name);
                if(!history) throw std::runtime_error("气动力结果无效");
                return sample(*history,fi,time).value;
            };
            channels.add("vectorForces",id,"ForceI","N",Vector3d{field("Fx"),field("Fy"),field("Fz")});
            channels.add("vectorForces",id,"PointI","mm",Vector3d{field("PointX"),field("PointY"),field("PointZ")});
            channels.add("vectorForces",id,"MomentCM","N·mm",Vector3d{field("Mx"),field("My"),field("Mz")});
        }
        if(!fi) sensorPosition=result.channels.size();
        for(const auto& controller:system.controllers){
            if(fi>=controller.history.size()||std::abs(controller.history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("PID 采样与结果帧时间轴不同步，没有沿用旧反馈填补缺失采样。");
            const auto& value=controller.history[fi];
            channels.scalar(QStringLiteral("controllers"),controller.id,QStringLiteral("PidTarget"),controller.feedbackUnit,value.target);channels.scalar(QStringLiteral("controllers"),controller.id,QStringLiteral("PidFeedback"),controller.feedbackUnit,value.feedback);
            channels.scalar(QStringLiteral("controllers"),controller.id,QStringLiteral("PidError"),controller.feedbackUnit,value.error);channels.scalar(QStringLiteral("controllers"),controller.id,QStringLiteral("PidOutput"),controller.outputUnit,value.output);
        }
        auto addAxisValues=[&](const QString& group,int id,const auto& runtime,const auto& sample){
            const auto a=actuatorAxisValues(runtime.definition,sample);
            channels.scalar(group,id,"StrokeChange","mm",a.strokeChangeMm);
            if(runtime.definition["mountMode"]=="Joint") {
                channels.scalar(group,id,"AxisDisplacement","mm",a.axisDisplacementMm);
                channels.scalar(group,id,"AxisVelocity","mm/s",a.axisVelocityMmS);
                channels.scalar(group,id,"AxisForce","N",a.axisForceN);
            }
        };
        for(const auto& entry:system.hydraulicCylinders){
            const int id=entry.first;
            const auto& history=entry.second->history;
            if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("液压缸采样与结果帧时间轴不同步。");
            const auto& value=history[fi];
            const QString src=QStringLiteral("hydraulicCylinders");
            channels.scalar(src,id,QStringLiteral("PressureA"),QStringLiteral("MPa"),value.pressureA);
            channels.scalar(src,id,QStringLiteral("PressureB"),QStringLiteral("MPa"),value.pressureB);
            channels.scalar(src,id,QStringLiteral("Force"),QStringLiteral("N"),value.forceN);
            channels.scalar(src,id,QStringLiteral("Stroke"),QStringLiteral("mm"),value.strokeMm);
            addAxisValues(src,id,*entry.second,value);
            channels.scalar(src,id,QStringLiteral("Velocity"),QStringLiteral("mm/s"),value.velocityMmS);
            channels.scalar(src,id,QStringLiteral("FlowA"),QStringLiteral("L/min"),value.flowALpm);
            channels.scalar(src,id,QStringLiteral("FlowB"),QStringLiteral("L/min"),value.flowBLpm);
            channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),value.command);
            channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),value.mechPowerW);
            channels.scalar(src,id,QStringLiteral("FluidPower"),QStringLiteral("W"),value.fluidPowerW);
        }
        for(const auto& entry:system.hydraulicMotors){
            const int id=entry.first;
            const auto& history=entry.second->history;
            if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("液压马达采样与结果帧时间轴不同步。");
            const auto& value=history[fi];
            const QString src=QStringLiteral("hydraulicMotors");
            channels.scalar(src,id,QStringLiteral("PressureA"),QStringLiteral("MPa"),value.pressureA);
            channels.scalar(src,id,QStringLiteral("PressureB"),QStringLiteral("MPa"),value.pressureB);
            channels.scalar(src,id,QStringLiteral("Torque"),QStringLiteral("N·mm"),value.torqueNmm);
            channels.scalar(src,id,QStringLiteral("Angle"),QStringLiteral("°"),value.angleDeg);
            channels.scalar(src,id,QStringLiteral("Speed"),QStringLiteral("rpm"),value.speedRpm);
            channels.scalar(src,id,QStringLiteral("FlowA"),QStringLiteral("L/min"),value.flowALpm);
            channels.scalar(src,id,QStringLiteral("FlowB"),QStringLiteral("L/min"),value.flowBLpm);
            channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),value.command);
            channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),value.mechPowerW);
            channels.scalar(src,id,QStringLiteral("FluidPower"),QStringLiteral("W"),value.fluidPowerW);
        }
        if(system.hydraulicCircuit){
            const auto& net=*system.hydraulicCircuit;
            for(const auto& entry:net.nodeHistories){
                const int id=entry.first;
                const auto& history=entry.second;
                if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                    throw std::runtime_error("液压节点采样与结果帧时间轴不同步。");
                const auto& value=history[fi];
                const QString src=QStringLiteral("hydraulicNodes");
                channels.scalar(src,id,QStringLiteral("Pressure"),QStringLiteral("MPa"),value.pressureMPa);
                channels.scalar(src,id,QStringLiteral("NetFlow"),QStringLiteral("L/min"),value.netFlowLpm);
            }
            for(const auto& entry:net.componentHistories){
                const int id=entry.first;
                const auto& history=entry.second;
                if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                    throw std::runtime_error("液压元件采样与结果帧时间轴不同步。");
                const auto& value=history[fi];
                const QString src=QStringLiteral("hydraulicComponents");
                channels.scalar(src,id,QStringLiteral("Flow"),QStringLiteral("L/min"),value.flowLpm);
                if(net.accumulatorIds.count(id)){
                    channels.scalar(src,id,QStringLiteral("GasPressure"),QStringLiteral("MPa"),value.gasPressureMPa);
                    channels.scalar(src,id,QStringLiteral("GasVolume"),QStringLiteral("L"),value.gasVolumeL);
                    channels.scalar(src,id,QStringLiteral("OilVolume"),QStringLiteral("L"),value.oilVolumeL);
                }else{
                    channels.scalar(src,id,QStringLiteral("DeltaPressure"),QStringLiteral("MPa"),value.deltaPressureMPa);
                    channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),value.powerW);
                    channels.scalar(src,id,QStringLiteral("SpoolPosition"),QStringLiteral(""),value.spoolPosition);
                    channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),value.command);
                    if(net.fourWayIds.count(id)){
                        channels.scalar(src,id,QStringLiteral("FlowA"),QStringLiteral("L/min"),value.flowALpm);
                        channels.scalar(src,id,QStringLiteral("FlowB"),QStringLiteral("L/min"),value.flowBLpm);
                    }
                }
            }
        }
        for(const auto& entry:system.electricMotors){
            const int id=entry.first;
            const auto& history=entry.second->history;
            if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("伺服电机采样与结果帧时间轴不同步。");
            const auto& v=history[fi];
            const QString src=QStringLiteral("electricMotors");
            channels.scalar(src,id,QStringLiteral("Current"),QStringLiteral("A"),v.currentA);
            channels.scalar(src,id,QStringLiteral("Voltage"),QStringLiteral("V"),v.voltageV);
            channels.scalar(src,id,QStringLiteral("BackEmf"),QStringLiteral("V"),v.backEmfV);
            channels.scalar(src,id,QStringLiteral("Torque"),QStringLiteral("N·mm"),v.torqueNmm);
            channels.scalar(src,id,QStringLiteral("Angle"),QStringLiteral("°"),v.angleDeg);
            channels.scalar(src,id,QStringLiteral("Speed"),QStringLiteral("rpm"),v.speedRpm);
            channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),v.command);
            channels.scalar(src,id,QStringLiteral("ElectricalPower"),QStringLiteral("W"),v.elecPowerW);
            channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),v.mechPowerW);
            channels.scalar(src,id,QStringLiteral("CopperLoss"),QStringLiteral("W"),v.copperLossW);
        }
        for(const auto& entry:system.ehaActuators){
            const int id=entry.first;
            const auto& history=entry.second->history;
            if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("EHA 作动器采样与结果帧时间轴不同步。");
            const auto& v=history[fi];
            const QString src=QStringLiteral("ehaActuators");
            channels.scalar(src,id,QStringLiteral("Stroke"),QStringLiteral("mm"),v.strokeMm);
            addAxisValues(src,id,*entry.second,v);
            channels.scalar(src,id,QStringLiteral("Velocity"),QStringLiteral("mm/s"),v.velocityMmS);
            channels.scalar(src,id,QStringLiteral("Force"),QStringLiteral("N"),v.forceN);
            channels.scalar(src,id,QStringLiteral("PressureA"),QStringLiteral("MPa"),v.pressureA);
            channels.scalar(src,id,QStringLiteral("PressureB"),QStringLiteral("MPa"),v.pressureB);
            channels.scalar(src,id,QStringLiteral("PumpSpeed"),QStringLiteral("rpm"),v.pumpSpeedRpm);
            channels.scalar(src,id,QStringLiteral("Current"),QStringLiteral("A"),v.currentA);
            channels.scalar(src,id,QStringLiteral("Voltage"),QStringLiteral("V"),v.voltageV);
            channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),v.command);
            channels.scalar(src,id,QStringLiteral("ElectricalPower"),QStringLiteral("W"),v.elecPowerW);
            channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),v.mechPowerW);
        }
        for(const auto& entry:system.emaActuators){
            const int id=entry.first;
            const auto& history=entry.second->history;
            if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                throw std::runtime_error("EMA 作动器采样与结果帧时间轴不同步。");
            const auto& v=history[fi];
            const QString src=QStringLiteral("emaActuators");
            channels.scalar(src,id,QStringLiteral("Stroke"),QStringLiteral("mm"),v.strokeMm);
            addAxisValues(src,id,*entry.second,v);
            channels.scalar(src,id,QStringLiteral("Velocity"),QStringLiteral("mm/s"),v.velocityMmS);
            channels.scalar(src,id,QStringLiteral("Force"),QStringLiteral("N"),v.forceN);
            channels.scalar(src,id,QStringLiteral("MotorSpeed"),QStringLiteral("rpm"),v.motorSpeedRpm);
            channels.scalar(src,id,QStringLiteral("Current"),QStringLiteral("A"),v.currentA);
            channels.scalar(src,id,QStringLiteral("Voltage"),QStringLiteral("V"),v.voltageV);
            channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),v.command);
            channels.scalar(src,id,QStringLiteral("ElectricalPower"),QStringLiteral("W"),v.elecPowerW);
            channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),v.mechPowerW);
        }
        if(system.electricDrive){
            const auto& drv=*system.electricDrive;
            for(const auto& entry:drv.supplyHistories){
                const int id=entry.first;
                const auto& history=entry.second;
                if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                    throw std::runtime_error("直流电源采样与结果帧时间轴不同步。");
                const auto& v=history[fi];
                const QString src=QStringLiteral("powerSupplies");
                channels.scalar(src,id,QStringLiteral("BusVoltage"),QStringLiteral("V"),v.busVoltageV);
                channels.scalar(src,id,QStringLiteral("SourceCurrent"),QStringLiteral("A"),v.sourceCurrentA);
                channels.scalar(src,id,QStringLiteral("LoadCurrent"),QStringLiteral("A"),v.loadCurrentA);
                channels.scalar(src,id,QStringLiteral("ChopperCurrent"),QStringLiteral("A"),v.chopperCurrentA);
                channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),v.powerW);
                channels.scalar(src,id,QStringLiteral("StoredEnergy"),QStringLiteral("J"),v.storedEnergyJ);
            }
            for(const auto& entry:drv.inverterHistories){
                const int id=entry.first;
                const auto& history=entry.second;
                if(fi>=history.size()||std::abs(history[fi].time-time)>1e-8*std::max(1.0,std::abs(time)))
                    throw std::runtime_error("伺服逆变器采样与结果帧时间轴不同步。");
                const auto& v=history[fi];
                const QString src=QStringLiteral("inverters");
                channels.scalar(src,id,QStringLiteral("BusVoltage"),QStringLiteral("V"),v.busVoltageV);
                channels.scalar(src,id,QStringLiteral("OutputVoltage"),QStringLiteral("V"),v.outputVoltageV);
                channels.scalar(src,id,QStringLiteral("PhaseCurrent"),QStringLiteral("A"),v.phaseCurrentA);
                channels.scalar(src,id,QStringLiteral("DcCurrent"),QStringLiteral("A"),v.dcCurrentA);
                channels.scalar(src,id,QStringLiteral("ModulationIndex"),QStringLiteral(""),v.modulationIndex);
                channels.scalar(src,id,QStringLiteral("Power"),QStringLiteral("W"),v.outputPowerW);
                channels.scalar(src,id,QStringLiteral("LossPower"),QStringLiteral("W"),v.lossW);
                channels.scalar(src,id,QStringLiteral("ControlSignal"),commandUnit(src,id),v.command);
            }
        }
        result.frames.push_back(std::move(frame));
    }
    channels.endFrames();
    for(const auto& runtime:flex){
        RigidFlexResult output;output.flexId=runtime.id;output.bodyId=runtime.bodyId;output.referenceNodes=runtime.result.node_x0;output.surfaceTriangles=runtime.result.surface_tris;
        output.sourceNodeIds=runtime.importedNodeIds;
        output.tetrahedra=runtime.tetrahedra;
        output.modeCount=runtime.result.n_modes;
        output.interfaceCount=static_cast<int>(runtime.result.interface_bodies.size());
        output.densityKgMm3=runtime.densityKgMm3;
        output.psiInternal=runtime.result.psi_internal;
        output.reducedDynamics=runtime.reducedDynamics;
        output.modalBasis=runtime.modalBasis;
        if(!runtime.importedBody)prepareAutoFlexContour(output);
        if(runtime.interfacePoses.empty())throw std::runtime_error("柔性体没有初始接口位姿。");
        output.initialInterfacePoses=runtime.referenceInterfacePoses.empty()?runtime.interfacePoses.front():runtime.referenceInterfacePoses;
        if(output.reducedDynamics && output.psiInternal.size()!=output.referenceNodes.size()*static_cast<std::size_t>(6*output.interfaceCount+output.modeCount))
            throw std::runtime_error("柔性体模态矩阵尺寸与节点/接口/模态数不一致。");
        const auto autoSource = input.document.entity("autoFlexBodies",runtime.id);
        const bool ownAuto = autoSource.value("enabled").toBool(true) && autoSource.value("targetBodyId").toInt(-1) == runtime.bodyId;
        for(const auto& frame:result.frames){
            const auto found=std::lower_bound(runtime.times.begin(),runtime.times.end(),frame.seconds-1e-9);
            if(found==runtime.times.end()||std::abs(*found-frame.seconds)>1e-8)throw std::runtime_error("柔性体采样与刚体结果时间轴不一致。");
            const std::size_t index=static_cast<std::size_t>(found-runtime.times.begin());output.nodePositions.push_back(runtime.nodePositions[index]);
            output.interfacePoses.push_back(runtime.interfacePoses.at(index));
            output.modalCoordinates.push_back(runtime.modalCoordinates.at(index));
            if(output.modeCount>0)channels.add(runtime.importedBody && !ownAuto ? QStringLiteral("importedMnfBodies") : QStringLiteral("autoFlexBodies"),runtime.id,QStringLiteral("ModalCoordinates"),QStringLiteral(""),runtime.modalCoordinates[index]);
        }
        result.flexBodies.push_back(std::move(output));
    }
    // 保持既有通道顺序，提交后直接转移测量序列，禁用第二次公式求值。
    result.channels.insert(result.channels.begin()+sensorPosition,std::make_move_iterator(observations.begin()),
                           std::make_move_iterator(observations.end()));
    appendNativeCableResults(system, result);
    channels.validate();
}

} // namespace MotionOcc
