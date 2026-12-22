#include "NativeInitialPose.h"
#include "NativeMotionRuntime.h"
#include "motion/physics/LinkMotorRotationSpeed.h"
#include "motion/physics/LinkMotorLinearSpeed.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
namespace {
constexpr double radians=.01745329251994329577;
[[noreturn]] void reject(const QString& why) {throw std::invalid_argument(why.toStdString());}
void checkScope(const NativeMotionDocument& doc) {
    for(const auto& group:{"autoFlexBodies","importedMnfBodies","flexibleCables","bodyDrives"})
        for(const auto& entry:doc.collection(group)) {
            const auto row=entry.toObject();
            if(!row.value("enabled").toBool(true)) continue;
            const QString message=QString(group)=="bodyDrives" ? "需要恢复独立体驱动的参考轨迹" : "需要恢复柔性变形或线缆内部状态";
            reject(QString("「%1」%2，暂不支持由此结果重建刚体初态。").arg(row.value("name").toString(group),message));
        }
}
class OffsetFunction final : public motion::MotionFunction {
public:
    OffsetFunction(std::shared_ptr<motion::MotionFunction> original,double offset):base(std::move(original)),shift(offset) {}
    OffsetFunction* Clone() const override {return new OffsetFunction(std::shared_ptr<motion::MotionFunction>(base->Clone()),shift);}
    double Get_y(double t) const override {return base->Get_y(t)+shift;}
    double Get_y_dx(double t) const override {return base->Get_y_dx(t);}
    double Get_y_dxdx(double t) const override {return base->Get_y_dxdx(t);}
private:
    std::shared_ptr<motion::MotionFunction> base;
    double shift;
};
template<class T> QJsonArray poseValues(const T& components) {
    QJsonArray v;
    for(double c:components) {
        if(!std::isfinite(c)) reject("所选帧包含非有限的位姿或速度。");
        v.append(c);
    }
    return v;
}
double number(const QJsonValue& value) {
    if(!value.isDouble() || !std::isfinite(value.toDouble())) reject("初始姿态缺少有效分量。");
    return value.toDouble();
}
motion::MotionVector<> vector3(const QJsonValue& value) {
    const auto v=value.toArray();
    if(v.size()!=3) reject("初始姿态的向量需要三个分量。");
    return {number(v[0]),number(v[1]),number(v[2])};
}
motion::Quaternion orientation(const QJsonObject& b) {
    const auto q=b.value("rotation").toArray();
    if(q.size()!=4) reject("初始姿态的旋转数据不完整。");
    motion::Quaternion rot(number(q[0]),number(q[1]),number(q[2]),number(q[3]));
    if(std::abs(rot.Length()-1.)>1.e-6) reject("初始姿态的方向不满足单位四元数条件。");
    rot.Normalize();
    return rot;
}
}
bool scenarioFromFrame(const NativeMotionDocument& doc,const RigidResult& result,int frame,
                       bool velocities,bool restartSequence,QJsonObject& scenario,QString& error) {
    error.clear();
    try {
        if(frame<0 || size_t(frame)>=result.frames.size()) reject("请选择有效的结果帧。");
        if(!result.flexBodies.empty()) reject("当前结果包含柔性体，无法从刚体位姿恢复变形。");
        checkScope(doc);
        auto sc=doc.entity("scenarios",result.scenarioId);
        if(sc.isEmpty()) reject("原方案已不在当前模型中。");
        auto& f=result.frames.at(frame);
        QJsonArray bodies;
        QSet<int> visited;
        for(const auto& b:f.bodies) {
            auto source=doc.entity("bodies",b.bodyId);
            if(source.isEmpty() || visited.contains(b.bodyId)) reject("结果与模型的运动体编号不一致。");
            visited.insert(b.bodyId);
            bodies.append(QJsonObject{{"id",b.bodyId},{"positionMm",poseValues(b.positionMm)},{"rotation",poseValues(b.rotation)},
                {"velocityMmS",poseValues(b.velocityMmS)},{"angularVelocityDegS",poseValues(b.angularVelocityDegS)},
                {"fixed",source.value("isFixed").toBool()}});
        }
        if(bodies.isEmpty()) reject("此结果没有保存刚体位姿。");
        QJsonObject initial;
        for(const auto& item:doc.collection("drives")) {
            auto drive=item.toObject();
            if(!drive.value("enabled").toBool(true)) continue;
            const auto mode=drive.value("controlMode").toString("Position");
            if(mode=="Force" || mode=="Torque") continue;
            int id=drive.value("id").toInt(-1);
            const auto it=std::find_if(result.channels.begin(),result.channels.end(),[&](const ResultChannel& c){
                return c.sourceType=="drives" && c.sourceId==id && c.variable=="ImposedValue";
            });
            if(it==result.channels.end() || it->components!=1 || it->values.size()!=result.frames.size() ||
               it->unit!=(drive.value("motionType")=="Rotation"?"°":"mm") || !std::isfinite(it->values[frame]))
                reject(QString("驱动 %1 的初始坐标未完整记录。").arg(id));
            initial[QString::number(id)]=it->values[frame];
        }
        sc.remove("id");
        sc["name"]=QString("%1 · 帧 %2 (%3 s)").arg(sc.value("name").toString()).arg(frame+1).arg(f.seconds,0,'g',8);
        sc["analysisType"]="Dynamic";
        sc["initialPose"]=QJsonObject{{"format",1},{"runId",result.runId},{"sourceScenarioId",result.scenarioId},
            {"frame",frame},{"seconds",f.seconds},{"inheritVelocity",velocities},{"bodies",bodies}};
        sc["initialDriveValues"]=initial;
        sc["sequenceEnabled"]=restartSequence && !sc.value("actionSequence").toArray().isEmpty();
        scenario=std::move(sc);
        return true;
    } catch(const std::exception& ex) {error=QString::fromUtf8(ex.what());return false;}
}

void applyInitialPose(NativeMotionSystem& sys,const NativeMotionInput& input) {
    const auto sc=input.document.entity("scenarios",input.scenario.id);
    if(!sc.contains("initialPose")) return;
    const auto p=sc.value("initialPose").toObject();
    if(p.value("format").toInt()!=1) reject("初始姿态版本不支持，无法装配。");
    if(sc.value("analysisType").toString()!="Dynamic") reject("由结果帧创建的初始姿态用于动力学方案。");
    checkScope(input.document);
    const auto samples=p.value("bodies").toArray();
    const bool inherit=p.value("inheritVelocity").toBool();
    std::set<int> used;
    for(auto sample:samples) {
        auto b=sample.toObject();
        int id=b.value("id").toInt(-1);
        if(!sys.nativeBodies.count(id) || !used.insert(id).second) reject("当前运动体与初态不一致。");
        auto body=sys.nativeBodies.at(id);
        auto pos=vector3(b.value("positionMm"));
        auto rot=orientation(b);
        if(b.value("fixed").toBool()!=body->GetBodyFixed()) reject(QString("运动体 %1 的固定状态已改变。").arg(id));
        if(body->GetBodyFixed()) continue;
        body->SetPos(pos);body->SetRot(rot);
        body->SetPos_dt(inherit?vector3(b.value("velocityMmS")):motion::VNULL);
        body->SetWvel_par(inherit?vector3(b.value("angularVelocityDegS"))*radians:motion::VNULL);
    }
    if(used.size()!=sys.nativeBodies.size()) reject("请检查新增或缺失的运动体，初始状态必须覆盖整个机构。");
    const auto values=sc.value("initialDriveValues").toObject();
    for(const auto& key:values.keys()) {
        bool ok=false;int id=key.toInt(&ok);
        if(!ok || !sys.nativeMotors.count(id)) reject("初始姿态引用的驱动已改变。");
        auto drive=input.document.entity("drives",id);
        double start=number(values.value(key))*(drive.value("motionType")=="Rotation"?radians:1.);
        auto motor=sys.nativeMotors.at(id);
        if(auto speed=std::dynamic_pointer_cast<motion::MotionLinkMotorRotationSpeed>(motor)) speed->SetAngleOffset(start);
        else if(auto speed=std::dynamic_pointer_cast<motion::MotionLinkMotorLinearSpeed>(motor)) speed->SetMotionOffset(start);
        else if(drive.value("controlMode").toString("Position")=="Position") {
            const auto fn=motor->GetMotorFunction();
            if(!fn) reject(QString("驱动 %1 缺少位移函数。").arg(id));
            motor->SetMotorFunction(std::make_shared<OffsetFunction>(fn,start-fn->Get_y(0)));
        } else reject(QString("驱动 %1 已改变控制方式，请重新生成初态。").arg(id));
    }
    sys.Update(0.,false);
}

QString checkInitialPose(const NativeMotionSystem& sys,const QJsonObject& sc) {
    if(!sc.contains("initialPose")) return {};
    auto p=sc.value("initialPose").toObject();
    double dv=0,dw=0;
    for(auto sample:p.value("bodies").toArray()) {
        auto b=sample.toObject();
        auto body=sys.nativeBodies.at(b.value("id").toInt(-1));
        const auto pos=vector3(b.value("positionMm"));
        const auto rot=orientation(b);
        auto dq=rot.GetConjugate()*body->GetRot();
        auto dp=(body->GetPos()-pos).Length();
        double angle=2*std::atan2(std::sqrt(dq.e1()*dq.e1()+dq.e2()*dq.e2()+dq.e3()*dq.e3()),std::abs(dq.e0()));
        if(dp>1.e-4 || angle>1.e-6)
            reject(QString("初态与当前约束不相容，运动体 %1 的位置偏差 %2 mm，转角偏差 %3°。")
                .arg(b.value("id").toInt()).arg(dp,0,'g',6).arg(angle/radians,0,'g',6));
        if(p.value("inheritVelocity").toBool()) {
            dv=std::max(dv,(body->GetPos_dt()-vector3(b.value("velocityMmS"))).Length());
            dw=std::max(dw,(body->GetWvel_par()/radians-vector3(b.value("angularVelocityDegS"))).Length());
        }
    }
    return QString("初态来自运行 %1 第 %2 帧 (%3 s)。%4 重新初始化接触、机电液、控制器、历史变量与时序，时间从零开始。")
        .arg(p.value("runId").toString()).arg(p.value("frame").toInt()+1).arg(p.value("seconds").toDouble(),0,'g',10)
        .arg(p.value("inheritVelocity").toBool()?QString("沿用刚体速度并按约束投影，最大修正 %1 mm/s、%2 °/s。")
             .arg(dv,0,'g',6).arg(dw,0,'g',6):QStringLiteral("按新方案重新建立相容速度。"));
}
} // namespace MotionOcc
