#include "NativeBodyLoads.h"
#include "NativeAerodynamics.h"
#include "NativeEvaluationError.h"
#include "NativeMotionRuntime.h"
#include "motion/physics/Load.h"
#include "motion/physics/LoadContainer.h"
#include <Eigen/Geometry>
#include <QRegularExpression>
#include <mutex>
#include <map>
#include <set>

namespace MotionOcc {
namespace {
using namespace MxPluginSdk;
using Vector=Eigen::Vector3d;
using Quaternion=Eigen::Quaterniond;

std::mutex& registryMutex() { static std::mutex m; return m; }
std::map<QString,const IBodyLoadProvider*>& registry() {
    static std::map<QString,const IBodyLoadProvider*> r;
    return r;
}
[[noreturn]] void fail(const QString& text){throw std::invalid_argument(text.toStdString());}

QVector<BodyLoadDefinition> descriptions(const NativeMotionDocument& doc,bool build) {
    QVector<BodyLoadDefinition> result;
    for(const auto& item:doc.collection("vectorForces")) {
        const auto row=item.toObject();
        if(row.value("enabled").toBool(true) && row["loadType"]=="Aerodynamic")
            result.append(aerodynamicDefinition(doc,row,build));
    }
    const auto extensions=doc.root.value("pluginExtensions").toObject();
    if (extensions.isEmpty()) return result;
    std::map<QString,const IBodyLoadProvider*> providers;
    { std::lock_guard<std::mutex> lock(registryMutex()); providers=registry(); }
    std::set<std::pair<QString,int>> seen;
    for(const auto& d:result) seen.emplace(d.collection,d.id);
    for (const QString& key:extensions.keys()) {
        const auto section=extensions[key].toObject();
        const auto it=providers.find(key);
        if (it==providers.end()) {
            if (build && section.value("requiresBodyLoads").toBool())
                fail(QString("当前工程启用了 %1 模块载荷，但未加载匹配的计算模块。").arg(key));
            continue;
        }
        QVector<BodyLoadDefinition> rows;
        QString why;
        if (!it->second->prepare(section,build,rows,why)) {
            if (build) fail(why.isEmpty()?QString("%1 载荷准备失败。").arg(key):why);
            continue;
        }
        for (const auto& row:rows) {
            if (build) {
                if (row.id<0 || row.bodyId<0 || row.collection.isEmpty() || row.prefix.isEmpty() || !row.law ||
                    !seen.emplace(row.collection,row.id).second)
                    fail(row.name+" 的载荷编号、模型或绑定不正确。");
                std::set<QString> fields;
                for (const auto& f:row.fields)
                    if (f.variable.isEmpty() || f.variable.contains('.') || !fields.insert(f.variable).second)
                        fail(row.name+" 的输出变量名无效或重复。");
            }
            result.push_back(row);
        }
    }
    return result;
}

Vec3 array(const Vector& v) {return {v.x(),v.y(),v.z()};}
Vector vector(const Vec3& a) {return Vector(a[0],a[1],a[2]);}
const std::string channelName(const BodyLoadDefinition& d,const BodyLoadField& f) {
    return (d.collection+"."+QString::number(d.id)+"."+f.variable).toStdString();
}

// 引擎按世界系线速度和局部角速度构造试探状态。残量与刚度、阻尼差分必须读取传入状态。
class NativeBodyLoad final:public motion::MotionLoadCustom {
public:
    NativeBodyLoad(const std::shared_ptr<motion::MotionBody>& b,const BodyLoadDefinition& d)
        :MotionLoadCustom(b),definition(d),body(b) {
        const auto p=body->GetPos();
        const auto q=body->GetRot();
        initialCenter={p.x(),p.y(),p.z()};
        q0=Quaternion(q.e0(),q.e1(),q.e2(),q.e3()).normalized();
        SetNameString("EXT_"+d.collection.toStdString()+"_"+std::to_string(d.id));
    }
    NativeBodyLoad* Clone() const override {return new NativeBodyLoad(*this);}
    bool IsStiff() override {return !body->GetBodyFixed();}
    void ComputeQ(motion::MotionState* x,motion::MotionStateDelta* v) override {
        const auto state=frame(GetMotionTime(),x,v);
        BodyLoadResult result;
        apply(state,result);
        const auto f=vector(result.forceN);
        const Vector torque=vector(result.momentNmm)+(vector(result.pointMm)-vector(state.centerMm)).cross(f);
        const auto& r=state.relativeRotation;
        const Quaternion q=Quaternion(r[0],r[1],r[2],r[3])*q0;
        load_Q.segment(0,3)=1000.*f;
        load_Q.segment(3,3)=1000.*(q.conjugate()*torque);
    }
    // 中心差分既覆盖随体接触点，也覆盖转动引起的速度变化。试探载荷不写入观测缓存。
    void ComputeJacobian(motion::MotionState* x,motion::MotionStateDelta* v,motion::MotionMatrixRef k,
                         motion::MotionMatrixRef r,motion::MotionMatrixRef m) override {
        motion::MotionState plus(7,nullptr),minus(7,nullptr);
        motion::MotionStateDelta step(6,nullptr),speed(6,nullptr);
        m.setZero();step.setZero(6,nullptr);
        // 有限道面或实测曲线的边界上，基点有效而差分的一侧可能落在域外。
        // 仅对探针退回单侧差分。基点或两侧均无效时仍报告真实错误，绝不外推。
        ComputeQ(x,v);
        const auto base=load_Q;
        auto column=[&](auto& matrix,int j,double h,motion::MotionState* a,motion::MotionState* b,
                        motion::MotionStateDelta* va,motion::MotionStateDelta* vb) {
            try { ComputeQ(a,va); }
            catch (const std::domain_error&) {
                ComputeQ(b,vb);matrix.col(j)=(load_Q-base)/h;
                return;
            }
            const auto qp=load_Q;
            try { ComputeQ(b,vb); }
            catch (const std::domain_error&) { matrix.col(j)=(base-qp)/h; return; }
            matrix.col(j)=(load_Q-qp)/(2*h);
        };
        motion::MotionStateDelta lowerSpeed(6,nullptr);
        for(int j=0;j<6;++j) {
            double h=j<3?1.e-5:1.e-7;
            step(j)=h; LoadStateIncrement(*x,step,plus);
            step(j)=-h;LoadStateIncrement(*x,step,minus);
            step(j)=0;
            column(k,j,h,&plus,&minus,v,v);
            h=std::max(j<3?1.e-5:1.e-7,std::abs((*v)(j))*1.e-6);
            speed=*v;speed(j)+=h;
            lowerSpeed=*v;lowerSpeed(j)-=h;
            column(r,j,h,x,x,&speed,&lowerSpeed);
        }
        load_Q=base;
    }
    double sample(double t,int i) {
        const auto state=frame(t,nullptr,nullptr);
        if (!cached || state.seconds!=last.seconds || state.centerMm!=last.centerMm ||
            state.relativeRotation!=last.relativeRotation || state.omegaRadS!=last.omegaRadS ||
            state.velocityMmS!=last.velocityMmS) {
            cached=false;
            apply(state,observed);
            last=state;cached=true;
        }
        return observed.outputs.at(i);
    }
private:
    BodyLoadDefinition definition;
    std::shared_ptr<motion::MotionBody> body;
    Vec3 initialCenter;
    Quaternion q0;
    BodyLoadFrame last;
    BodyLoadResult observed;
    bool cached=false;
    BodyLoadFrame frame(double time,const motion::MotionState* x,const motion::MotionStateDelta* v) const {
        BodyLoadFrame s;
        s.seconds=time;s.initialCenterMm=initialCenter;
        const auto rot=body->GetRot();
        const Quaternion q=(x?Quaternion((*x)(3),(*x)(4),(*x)(5),(*x)(6)):
            Quaternion(rot.e0(),rot.e1(),rot.e2(),rot.e3())).normalized();
        auto delta=q*q0.conjugate();
        if (delta.w()<0.) delta.coeffs()*=-1.;
        s.relativeRotation={delta.w(),delta.x(),delta.y(),delta.z()};
        s.centerMm=x?Vec3{(*x)(0),(*x)(1),(*x)(2)}:array(body->GetPos().eigen());
        s.velocityMmS=v?Vec3{(*v)(0),(*v)(1),(*v)(2)}:array(body->GetPos_dt().eigen());
        s.omegaRadS=v?array(q*Vector((*v)(3),(*v)(4),(*v)(5))):array(body->GetWvel_par().eigen());
        return s;
    }
    void apply(const BodyLoadFrame& state,BodyLoadResult& result) const {
        QString why;
        if (!definition.law->evaluate(state,result,why)) {
            const auto message=QString("%1 在 %2 s 无法求值。%3").arg(definition.name).arg(state.seconds,0,'g',12).arg(why);
            if (definition.collection=="vectorForces")
                throw NativeEvaluationError(definition.collection,definition.id,message);
            throw std::domain_error(message.toStdString());
        }
        if (!vector(result.forceN).allFinite() || !vector(result.pointMm).allFinite() ||
            !vector(result.momentNmm).allFinite() || result.outputs.size()!=definition.fields.size() ||
            !std::all_of(result.outputs.begin(),result.outputs.end(),[](double v){return std::isfinite(v);}))
            fail(definition.name+" 返回非有限值或输出数量不匹配。");
    }
};
}

bool registerBodyLoadProvider(const MxPluginSdk::IBodyLoadProvider* provider) {
    if (!provider || provider->sectionKey().isEmpty()) return false;
    std::lock_guard<std::mutex> lock(registryMutex());
    return registry().emplace(provider->sectionKey(),provider).second;
}

QJsonObject bodyLoadInputs(QJsonObject extensions) {
    std::map<QString,const MxPluginSdk::IBodyLoadProvider*> providers;
    { std::lock_guard<std::mutex> lock(registryMutex()); providers=registry(); }
    for (const auto& item:providers) if (extensions.value(item.first).isObject()) {
        const auto physical=item.second->physicalInputs(extensions.value(item.first).toObject());
        if (physical.isEmpty()) extensions.remove(item.first);
        else extensions.insert(item.first,physical);
    }
    return extensions;
}

QStringList bodyLoadUsers(const NativeMotionDocument& doc,int bodyId) {
    QStringList names;
    for (const auto& d:descriptions(doc,false)) if (d.bodyId==bodyId) names<<d.name;
    return names;
}

QVector<NativeSignal> bodyLoadSignals(const NativeMotionDocument& doc) {
    QVector<NativeSignal> fields;
    for (const auto& d:descriptions(doc,false)) for (const auto& f:d.fields)
        fields.push_back({d.collection,d.id,d.prefix+QString::number(d.id)+"_"+f.variable,d.name,f.title,
                          f.variable,f.unit,d.group,false});
    return fields;
}

void installNativeBodyLoads(NativeMotionSystem& system,const NativeMotionDocument& doc) {
    const auto defs=descriptions(doc,true);
    if (defs.empty()) return;
    auto container=std::make_shared<motion::MotionLoadContainer>();
    for (const auto& d:defs) {
        auto b=system.nativeBodies.find(d.bodyId);
        if (b==system.nativeBodies.end() || !b->second || system.importedMnfBodyIds.count(d.bodyId))
            fail(d.name+" 未绑定可用的刚性运动体。请重新选择。");
        auto load=std::make_shared<NativeBodyLoad>(b->second,d);
        container->Add(load);
        for (int i=0;i<d.fields.size();++i) {
            const auto& f=d.fields[i];
            system.RegisterOutputChannel(channelName(d,f),f.unit.toStdString(),
                [load,i](const motion::MotionSystem&,double t){return load->sample(t,i);},
                (d.name+" · "+f.title).toStdString());
        }
    }
    system.AddOtherPhysicsItem(container);
}
}
