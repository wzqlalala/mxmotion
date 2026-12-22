#include "NativeBodyLoads.h"
#include "NativeCableReferences.h"
#include "NativeMeasurementReplay.h"
#include "NativeMeasurements.h"
#include "NativeMeasurementSignals.h"
#include <QRegularExpression>
#include <QJsonDocument>

namespace MotionOcc {
namespace {
using Q=motion::measure::Quantity;
constexpr double radians=.01745329251994329577;
motion::MotionVec3 components(const Vector3d& a,double scale=1.) { return {a[0]*scale,a[1]*scale,a[2]*scale}; }

class ReplayFrame {
public:
    ReplayFrame(const RigidResult& history,const NativeMeasure& s,const NativeMotionDocument& doc):results(history),root(s),spec(s) {
        for(const auto& c:results.channels)
            channels.emplace(std::make_tuple(c.sourceType,c.sourceId,c.variable),&c);
        if(!s.expression.isEmpty()) program=physicalSensorProgram(doc,s,[this](const NativeMeasure& target,motion::measure::Component axis,double){
            const auto read=sampleSensor(target);
            if(read.size()==1) return read[0];
            motion::measure::Sample value(motion::measure::Vector(read[0],read[1],read[2]));
            return value.select(axis);
        });
    }
    motion::measure::DistanceSegment segment(size_t frame) {
        fi=frame;
        motion::measure::View view;
        view.body=[this](int id){return state(id);};
        return motion::measure::distanceSegment(root,view);
    }
    std::vector<double> evaluate(size_t frame) {
        fi=frame;
        if(program) return {program(results.frames[frame].seconds)};
        return sampleSensor(root);
    }
private:
    std::vector<double> sampleSensor(const NativeMeasure& target) {
        spec=target;
        motion::measure::View view;
        view.body=[this](int id){return state(id);};
        view.joint=[this](int id)->const motion::joint_result& {return joint(id);};
        view.drive=[this](int id)->const motion::motion_result& {return drive(id);};
        if(!spec.kind.isEmpty()) {
            const int count=motion::measure::isVector(spec.quantity)?3:1;
            auto raw=sample(spec.kind,spec.source,spec.variable,count);
            const auto* ch=channels.at({spec.kind,spec.source,spec.variable});
            if(ch->unit!=nativeMeasureUnit(spec)) throw std::invalid_argument("原始通道单位不匹配");
            if(count==1) return {*raw};
            motion::measure::Vector v(raw[0],raw[1],raw[2]);
            if(spec.axes>=0) v=state(spec.axes).rpos.RotateBack(v);
            return {v.x(),v.y(),v.z()};
        }
        if(spec.quantity==Q::JointCoordinate || spec.quantity==Q::JointRate) {
            for(const auto& p:results.frames[fi].joints)
                if(p.jointId==spec.source) return {spec.quantity==Q::JointRate?p.speed:p.position};
            throw std::runtime_error("未保存该运动副的坐标或速度");
        }
        return nativeSensorSample(spec,view);
    }
private:
    const RigidResult& results;
    const NativeMeasure& root;
    NativeMeasure spec;
    NativeMeasureFormula program;
    size_t fi=0;
    motion::joint_result j{};
    motion::motion_result d{};
    std::map<std::tuple<QString,int,QString>,const ResultChannel*> channels;
    const double* sample(QString type,int id,QString variable,int count) const {
        auto it=channels.find({type,id,variable});
        if(it==channels.end() || it->second->components!=count || it->second->values.size()!=results.frames.size()*count)
            throw std::runtime_error(QString("未保存完整的 %1/%2/%3 通道").arg(type).arg(id).arg(variable).toStdString());
        return it->second->values.data()+fi*count;
    }
    motion::MotionVec3 vec(QString type,int id,QString name,double scale=1.) const {
        const auto* p=sample(type,id,name,3);
        return {p[0]*scale,p[1]*scale,p[2]*scale};
    }
    motion::state_kinematic state(int id) const {
        const auto& frame=results.frames[fi];
        for(const auto& b:frame.bodies) if(b.bodyId==id) {
            motion::state_kinematic state{};
            state.pos=components(b.positionMm);
            state.vel=components(b.velocityMmS);
            state.rvel=components(b.angularVelocityDegS,radians);
            state.rpos=motion::Quaternion(b.rotation[0],b.rotation[1],b.rotation[2],b.rotation[3]);
            if(motion::measure::availability(spec.quantity)==motion::measure::Availability::Acceleration) {
                state.acc=vec("bodies",id,"Acceleration");
                state.racc=vec("bodies",id,"AngularAcceleration",radians);
            }
            return state;
        }
        throw std::runtime_error(QString("未保存运动体 %1 的位姿").arg(id).toStdString());
    }
    const motion::joint_result& joint(int id) {
        j.reaction_force=vec("joints",id,"ReactionForce",1000.);
        if(spec.quantity==Q::JointTorque || spec.quantity==Q::JointTorqueOnI) {
            j.reaction_torque=vec("joints",id,"ReactionTorque",1000.);
            j.node_J.pos=vec("joints",id,"PositionJ");
            j.node_I.pos=vec("joints",id,"Position");
        }
        if(spec.quantity==Q::JointTorqueOnI || spec.quantity==Q::JointForceOnI) {
            const auto e=vec("joints",id,"RotationJ",radians);
            motion::Quaternion x,y,z;
            x.Q_from_AngX(e.x);y.Q_from_AngY(e.y);z.Q_from_AngZ(e.z);
            j.node_J.rpos=y*x*z;
        }
        return j;
    }
    const motion::motion_result& drive(int id) {
        const QString variable=spec.variable;
        switch(spec.quantity) {
        case Q::DriveReactionForce:d.reaction_force=vec("drives",id,variable,1000.);break;
        case Q::DriveReactionTorque:d.reaction_torque=vec("drives",id,variable,1000.);break;
        case Q::DriveForce:d.actuation_force=vec("drives",id,variable,1000.);break;
        case Q::DriveTorque:d.actuation_torque=vec("drives",id,variable,1000.);break;
        default: {
            const double v=*sample("drives",id,variable,1)*(spec.rotational?radians:1.);
            if(spec.quantity==Q::DriveInput) d.imposed_value=v;
            if(spec.quantity==Q::DriveSpeed) d.imposed_speed=v;
            if(spec.quantity==Q::DriveAcceleration) d.imposed_acc=v;
            break;
        }
        }
        return d;
    }
};
}
bool replayMeasurement(const NativeMotionDocument& doc,const QJsonObject& row,
                       const RigidResult& result,ResultChannel& out,QString& error,QVector<ResultChannel>* rulerChannels) {
    try {
        if(result.frames.empty()) throw std::runtime_error("没有有效的原始帧");
        const auto spec=nativeMeasure(row,&doc);
        ReplayFrame evaluator(result,spec,doc);
        ResultChannel ch{"sensors",row.value("id").toInt(),"SensorValue",nativeMeasureUnit(spec),
                         motion::measure::isVector(spec.quantity)?3:1,{}};
        const bool unwrap=spec.quantity==Q::Twist;
        const bool ruler=rulerChannels && motion::measure::hasDistanceSegment(spec.quantity);
        ResultChannel a{"sensors",ch.sourceId,"RulerPointA","mm",3,{}},b{"sensors",ch.sourceId,"RulerPointB","mm",3,{}};
        ch.values.reserve(ch.components*result.frames.size());
        for(size_t fi=0;fi<result.frames.size();++fi) {
            if(ruler) {
                const auto p=evaluator.segment(fi);
                ch.values.push_back(p.value_mm);
                a.values.insert(a.values.end(),{p.a_mm.x(),p.a_mm.y(),p.a_mm.z()});
                b.values.insert(b.values.end(),{p.b_mm.x(),p.b_mm.y(),p.b_mm.z()});
                continue;
            }
            auto values=evaluator.evaluate(fi);
            if(unwrap && fi) values[0]+=360.*std::floor((ch.values.back()-values[0])/360.+.5);
            ch.values.insert(ch.values.end(),values.begin(),values.end());
        }
        if(ruler){rulerChannels->push_back(std::move(a));rulerChannels->push_back(std::move(b));}
        out=std::move(ch);error.clear();return true;
    } catch(const std::exception& ex) {
        error=QString("测量「%1」无法从本次结果补算。%2").arg(row.value("name").toString(),measurementDiagnostic(ex));
        return false;
    }
}

namespace {
const QStringList consumers={"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques",
    "springs","drives","controllers","scenarios","controlInputs","bodyDrives","sensors",
    "hydraulicCylinders","hydraulicMotors","hydraulicNodes","hydraulicComponents",
    "electricMotors","ehaActuators","emaActuators","powerSupplies","inverters"};
const QStringList functions={"expression","forceFunction","torqueFunction","dampingFunction",
    "commandExpression","pressureExpression","speedExpression","voltageExpression","flowExpression"};
void collectIds(QSet<int>& result,const QString& text) {
    static const QRegularExpression ref(R"(\bS([0-9]+)(?:_(?:X|Y|Z|Mag))?\b)");
    auto matches=ref.globalMatch(text);
    while(matches.hasNext()) result.insert(matches.next().captured(1).toInt());
}
}
QSet<int> inputMeasurements(const NativeMotionDocument& doc,int scenarioId) {
    QSet<int> result;
    for(const auto& kind:consumers) {
        if(kind=="sensors") continue;
        for(const auto& v:doc.collection(kind)) {
            const auto row=v.toObject();
            if(!row.value("enabled").toBool(true)) continue;
            if(kind=="scenarios" && scenarioId>=0 && row.value("id").toInt(-1)!=scenarioId) continue;
            if(row.value("feedbackSource")=="Sensor") result.insert(row.value("feedbackSensorId").toInt(-1));
            if(row.value("sequenceEnabled").toBool()) for(const auto& action:row.value("actionSequence").toArray()) {
                const auto a=action.toObject();
                if(!a.value("enabled").toBool(true)) continue;
                result.insert(a.value("sensorId").toInt(-1));
                collectIds(result,a.value("condition").toString());
            }
            for(const auto& key:functions) collectIds(result,row.value(key).toString());
        }
    }
    result.remove(-1);
    QSet<int> visited;
    while(visited.size()<result.size()) {
        const auto pending=result-visited;
        if(pending.isEmpty()) break;
        for(int id:pending) {
            visited.insert(id);
            auto row=doc.entity("sensors",id);
            if(row.value("sensorType")=="Expression") collectIds(result,row.value("expression").toString());
        }
    }
    return result;
}
bool measurementIsInput(const NativeMotionDocument& doc,int id) {
    return id>=0 && inputMeasurements(doc).contains(id);
}

QStringList expressionDependents(const NativeMotionDocument& doc,const QString& source,int id) {
    const QMap<QString,QString> prefixes{{"sensors","S"},{"bodies","B"},{"markers","M"},{"joints","J"},{"drives","D"}};
    auto prefix=prefixes.value(source);
    if(prefix.isEmpty()) for(const auto& f:nativeSignalVariables(doc)) if(f.kind==source && f.id==id) {
        prefix=f.token.section('_',0,0);
        prefix.chop(QString::number(id).size());
        break;
    }
    if(prefix.isEmpty()) return cableUsers(doc,source,id);
    const QRegularExpression ref("\\b"+prefix+QString::number(id)+"(?:_\\w+)?\\b");
    QStringList result;
    if (source=="bodies") result=bodyLoadUsers(doc,id);
    result.append(cableUsers(doc,source,id));
    for(const auto& kind:consumers) for(const auto& v:doc.collection(kind)) {
        const auto row=v.toObject();
        if(kind==source && row.value("id").toInt(-1)==id) continue;
        bool uses=false;
        if(source=="sensors" && row.value("feedbackSource")=="Sensor" && row.value("feedbackSensorId").toInt(-1)==id) uses=true;
        if(kind=="sensors") {
            auto type=row.value("sensorType").toString();
            if(type=="Output" && row.value("sourceType")==source && row.value("sourceId").toInt(-1)==id) uses=true;
            if(source=="drives" && type=="DriveActuation" && row.value("targetDriveId").toInt(-1)==id) uses=true;
            if(source=="joints" && type=="JointReaction" && row.value("targetJointId").toInt(-1)==id) uses=true;
            if(source=="bodies") {
                if(type.startsWith("Body") && row.value("targetBodyId").toInt(-1)==id) uses=true;
                if(type=="Distance") for(auto k:{"pointA","pointB"})
                    if(row.value(k).toObject().value("bodyId").toInt(-1)==id) uses=true;
                if(type=="Angle") for(auto k:{"axisBodyId","bodyAId","bodyBId"}) if(row.value(k).toInt(-1)==id) uses=true;
                if(row.value("coordSystem")=="BodyFixed" && row.value("referenceBodyId").toInt(-1)==id) uses=true;
                if(type=="JointReaction" && row.value("useMomentPoint").toBool() && row.value("momentPoint").toObject().value("bodyId").toInt(-1)==id) uses=true;
            }
        }
        for(const auto& a:row.value("actionSequence").toArray()) {
            const auto o=a.toObject();
            if((source=="sensors" && o.value("sensorId").toInt(-1)==id) ||
                (source=="drives" && o.value("driveId").toInt(-1)==id) ||
                ref.match(o.value("condition").toString()).hasMatch()) uses=true;
        }
        for(const auto& key:functions) if(ref.match(row.value(key).toString()).hasMatch()) uses=true;
        if(uses) result.append(row.value("name").toString(kind)+" #"+QString::number(row.value("id").toInt(-1)));
    }
    return result;
}
} // namespace MotionOcc
