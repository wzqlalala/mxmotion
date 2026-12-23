#include "NativeMarkerRelations.h"
#include "NativeCoordinateCouplings.h"
#include "NativeMarkerLoads.h"
#include "NativeSignalTable.h"
#include "NativeMotionRuntime.h"
#include "motion/physics/LinkDistance.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LoadsBody.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/Marker.h"
#include <stdexcept>

namespace MotionOcc {
namespace {
using AxialLink=motion::MotionLinkTSDA;
using AxialVariables=motion::MotionVectorDynamic<>;

// 把状态放在求解器的速度未知量中。回退、步长调整和牛顿迭代都由同一时间积分器处理。
class AxialFeedback final : public AxialLink::ODE, public AxialLink::ForceFunctor {
public:
    explicit AxialFeedback(const QJsonObject& row)
    {
        const auto state=row["axialState"].toObject();
        force=state["quantity"]=="Force";
        sign=state["sign"].toDouble();
        initial=state[force?"initialN":"initialMm"].toDouble();
        rate=state["ratePerS"].toDouble();
        center=state[force?"equilibriumN":"equilibriumMm"].toDouble();
        stiffness=row["stiffness"].toDouble();
        damping=row["dampingEnabled"].toBool(true)?row["damping"].toDouble():0;
        rest=row["freeValue"].toDouble();
        preload=row["preload"].toDouble();
        guided=state.contains("direction");
        const auto d=state["direction"].toObject();
        if (guided) axis=motion::MotionVector<>(d["x"].toDouble(),d["y"].toDouble(),d["z"].toDouble()).GetNormalized();
    }
    int GetNumStates() const override { return 1; }
    void SetInitialConditions(AxialVariables& x,const AxialLink&) override { x[0]=initial; }
    void CalculateRHS(double,const AxialVariables& x,AxialVariables& rhs,const AxialLink& link) override
    {
        rhs[0]=(force?0.:link.GetVelocity())-rate*(x[0]-center);
    }
    double evaluate(double,double,double length,double velocity,const AxialLink& link) override
    {
        if (!(length>1.e-10) || (guided &&
            motion::Vdot(link.GetPoint1Abs()-link.GetPoint2Abs(),axis)<length*(1.-1.e-7)))
            throw std::runtime_error("状态反馈的两端重合、越过或偏离导向，请检查行程和标记点。");
        const auto state=link.GetStates()[0];
        const auto stretch=(force?length:state)-rest;
        return 1000.*(preload-stiffness*stretch-damping*velocity+(force?sign*state:0.));
    }
private:
    double initial,rate,center,stiffness,damping,rest,preload;
    bool guided=false,force=false;
    double sign=0;
    motion::MotionVector<> axis=motion::VNULL;
};

std::shared_ptr<AxialLink> feedbackLink(NativeMotionSystem& system,int id)
{
    const auto key=std::to_string(id);
    for (const auto& item:system.Get_linklist()) {
        if (item->GetNameString()!=key) continue;
        if (auto link=std::dynamic_pointer_cast<AxialLink>(item)) return link;
    }
    throw std::runtime_error("找不到反馈状态对应的拉压弹簧。");
}

class AxialTableForce final : public AxialLink::ForceFunctor {
public:
    AxialTableForce(const NativeMotionDocument& doc,const QJsonObject& definition):table(doc,definition) {}
    double evaluate(double time,double,double length,double speed,const AxialLink&) override
    {
        if (!(length>1.e-10)) throw std::runtime_error("曲线力的两个端点重合，无法确定力的方向。");
        return 1000.*table.value(time,length,speed);
    }
private:
    NativeSignalTable table;
};

void installAxialFeedback(NativeMotionSystem& system,const NativeMotionDocument& doc)
{
    for (const auto& value:doc.collection("springs")) {
        const auto row=value.toObject();
        if (!row["enabled"].toBool(true) || !(row.contains("axialState") || row.contains("tableFunction"))) continue;
        const auto link=feedbackLink(system,row["id"].toInt(-1));
        if (link->HasForceFunctor() || link->GetStates().size()!=0)
            throw std::runtime_error("拉压弹簧已有其他力函数或状态，无法叠加反馈方程。");
        if (row.contains("tableFunction")) {
            link->RegisterForceFunctor(std::make_shared<AxialTableForce>(doc,row["tableFunction"].toObject()));
            continue;
        }
        const auto law=std::make_shared<AxialFeedback>(row);
        link->RegisterODE(law);
        link->GetInternalVariables()->GetMassDiagonal().setOnes();
        link->SetStates(link->GetStates());
        link->RegisterForceFunctor(law);
    }
}

std::string pointKey(const QJsonObject& row,const char* name)
{
    const int id=row[name].toInt(-1);
    if (id<0) throw std::runtime_error("关系缺少标记点，请重新选择两端。");
    return "UM_"+std::to_string(id);
}

std::shared_ptr<motion::MotionBody> endBody(NativeMotionSystem& system,const NativeMotionDocument& doc,
                                             const QJsonObject& row,const char* name)
{
    const auto marker=doc.entity("markers",row[name].toInt(-1));
    if (marker.isEmpty()) throw std::runtime_error("定长约束缺少端点。");
    const int id=marker["bodyId"].toInt(-1);
    const auto body=system.SearchBody(id<0?"ground":std::to_string(id).c_str());
    if (!body) throw std::runtime_error("定长约束仅支持刚体上的标记点。");
    return body;
}
}

void prepareMarkerFields(NativeMotionSystem& system,const NativeMotionDocument& doc)
{
    // 引用安装标记的衬套是六向对角场力。两个受力点、作用端和基端各自独立，
    // 位置差在基端产生的平衡力矩由场力元在试算状态中一并计算。
    for (const auto& value:doc.collection("vectorForces")) {
        const auto o=value.toObject();
        if (!o["enabled"].toBool(true) || o["loadType"]!="Bushing" ||
            (!o.contains("markerIId") && !o.contains("markerJId"))) continue;
        motion::ADMFieldElement field{};
        field.id="BUSHFIELD_"+std::to_string(o["id"].toInt());
        field.marker_I=pointKey(o,"markerIId");
        field.marker_J=pointKey(o,"markerJId");
        const auto k=o["stiffness"].toArray(),c=o["damping"].toArray();
        const auto force=o["preloadForce"].toArray(),torque=o["preloadTorque"].toArray();
        if (k.size()!=6 || c.size()!=6 || force.size()!=3 || torque.size()!=3)
            throw std::runtime_error("请补齐衬套六向刚度、阻尼和预载。");
        field.has_K=true;field.has_C=true;
        for (int i=0;i<6;++i) {
            field.length[i]=0.;
            field.force[i]=1000.*(i<3?force[i]:torque[i-3]).toDouble();
            for (int j=0;j<6;++j) {
                field.matrix[i][j]=i==j?1000.*k[i].toDouble():0.;
                field.damping_matrix[i][j]=i==j?1000.*c[i].toDouble():0.;
            }
        }
        if (!system.field_map.emplace(field.id,field).second)
            throw std::runtime_error("衬套重复装配。");
    }
    for (const auto& value:doc.collection("matrixFields")) {
        const auto o=value.toObject();
        if (!o["enabled"].toBool(true)) continue;
        motion::ADMFieldElement field;
        field.id="FIELD_"+std::to_string(o["id"].toInt());
        field.marker_I=pointKey(o,"markerIId");
        field.marker_J=pointKey(o,"markerJId");
        const auto k=o["stiffnessMatrix"].toArray();
        const auto c=o["dampingMatrix"].toArray();
        const auto ref=o["reference"].toArray();
        const auto initial=o["preload"].toArray();
        field.has_K=true;
        field.has_cratio=o.contains("dampingRatioTime");
        field.has_C=!field.has_cratio;
        if (k.size()!=36 || ref.size()!=6 || initial.size()!=6 || (field.has_C && c.size()!=36) ||
            (field.has_cratio && !c.isEmpty())) throw std::runtime_error("矩阵场力的刚度、阻尼或预载不完整。");
        field.cratio=o["dampingRatioTime"].toDouble();
        // 输入位移和转角使用 mm、rad，矩阵每行的 N 或 N·mm 换为引擎的 mN 或 mN·mm。
        for (int i=0;i<6;++i) {
            field.length[i]=ref[i].toDouble();
            field.force[i]=1000.*initial[i].toDouble();
            for (int j=0;j<6;++j) {
                field.matrix[i][j]=1000.*k[i*6+j].toDouble();
                if (field.has_C) field.damping_matrix[i][j]=1000.*c[i*6+j].toDouble();
            }
        }
        if (!system.field_map.emplace(field.id,field).second)
            throw std::runtime_error("矩阵场力重复装配。");
    }
}

void installDistanceConstraints(NativeMotionSystem& system,const NativeMotionDocument& doc)
{
    installCoordinateCouplings(system,doc);
    installMarkerLoads(system,doc);
    installAxialFeedback(system,doc);
    for (const auto& value:doc.collection("distanceConstraints")) {
        const auto o=value.toObject();
        if (!o["enabled"].toBool(true)) continue;
        const auto a=endBody(system,doc,o,"markerIId");
        const auto b=endBody(system,doc,o,"markerJId");
        const auto i=system.SearchMarker(pointKey(o,"markerIId").c_str());
        const auto j=system.SearchMarker(pointKey(o,"markerJId").c_str());
        const double length=o["length"].toDouble();
        if (!i || !j || a==b || !(length>0))
            throw std::runtime_error("定长约束需要不同刚体上的两个标记点和有效长度。");
        const auto x=i->GetAbsCoord().pos,y=j->GetAbsCoord().pos;
        if (std::abs((x-y).Length()-length)>1e-6*std::max(1.,length))
            throw std::runtime_error("当前两点距离与规定长度不符，请检查装配初态。");
        const auto link=motion_types::make_shared<motion::MotionLinkDistance>();
        link->SetNameString("DIST_"+std::to_string(o["id"].toInt()));
        link->Initialize(a,b,false,x,y,false,length);
        system.AddLink(link);
    }
}

// 读取求解实际装配的力元。迭代试探态和被回退的步不写入结果。
MarkerRelationHistory::MarkerRelationHistory(NativeMotionSystem& system,
                                            const NativeMotionDocument& doc)
{
    using Vec=motion::MotionVector<>;
    for (const auto& value:doc.collection("springs")) {
        const auto row=value.toObject();
        if (!row["enabled"].toBool(true) || !row.contains("axialState")) continue;
        const int id=row["id"].toInt();
        const auto link=feedbackLink(system,id);
        const auto state=row["axialState"].toObject();
        const bool force=state["quantity"]=="Force";
        const double rate=state["ratePerS"].toDouble(),center=state[force?"equilibriumN":"equilibriumMm"].toDouble();
        const auto offset=channels.size();
        channels.push_back({"springs",id,force?"ForceState":"StateLength",force?"N":"mm",1,{}});
        channels.push_back({"springs",id,force?"ForceStateRate":"StateRate",force?"N/s":"mm/s",1,{}});
        readers.push_back([link,offset,rate,center,force](std::vector<ResultChannel>& out) {
            const double x=link->GetStates()[0],v=force?0.:link->GetVelocity();
            out[offset].values.push_back(x);
            out[offset+1].values.push_back(v-rate*(x-center));
        });
    }
    registerMarkerLoadResults(system,doc,channels,readers);
    registerCoordinateCouplings(system,doc,channels,readers);
    using Bush=motion::MotionLoadBodyBodyBushingGeneric;
    if (!system.bushings_map.empty()) {
        std::vector<std::shared_ptr<Bush>> loads;
        for (const auto& item:system.Get_otherphysicslist()) {
            auto group=std::dynamic_pointer_cast<motion::MotionLoadContainer>(item);
            if (!group) continue;
            for (const auto& load:group->GetLoadList()) {
                if (auto b=std::dynamic_pointer_cast<Bush>(load)) loads.push_back(std::move(b));
            }
        }
        // 引擎按刚度定义表的迭代顺序一次装配。逐个复核实际作用体，禁止错误关联历史。
        if (loads.size()!=system.bushings_map.size())
            throw std::runtime_error("衬套的实际装配数量与定义不一致，无法定位受力端。");
        size_t index=0;
        for (const auto& item:system.bushings_map) {
            auto b=loads[index++];
            const auto& def=item.second;
            const auto mi=system.SearchMarker(def.marker_I.c_str());
            const auto mj=system.SearchMarker(def.marker_J.c_str());
            if (!mi || !mj || b->GetBodyA().get()!=mi->GetBody() || b->GetBodyB().get()!=mj->GetBody())
                throw std::runtime_error("未能核对衬套的两个安装端。");
            const int id=std::stoi(def.id);
            const size_t offset=channels.size();
            for (const auto& name:{"ForceI","ForceJ","TorqueI","TorqueJ"})
                channels.push_back({"vectorForces",id,name,name[0]=='F'?"N":"N·mm",3,{}});
            channels.push_back({"vectorForces",id,"Magnitude","N",1,{}});
            readers.push_back([b,offset](std::vector<ResultChannel>& out) {
                // 用已接受的两端状态重算一次弹性载荷，防止保留最后一次数值切线扰动的值。
                std::static_pointer_cast<motion::MotionLoadBase>(b)->ComputeQ(nullptr,nullptr);
                const auto base=b->GetAbsoluteFrameB();
                const Vec force=base.TransformDirectionLocalToParent(b->GetForce())*.001;
                const Vec torque=base.TransformDirectionLocalToParent(b->GetTorque())*.001;
                const auto put=[&](int column,const Vec& value) {
                    auto& dest=out[offset+column].values;
                    dest.insert(dest.end(),{value.x(),value.y(),value.z()});
                };
                put(0,-force);put(1,force);
                put(2,-torque);put(3,torque);
                out[offset+4].values.push_back(force.Length());
            });
        }
    }
    for (const auto& item:doc.collection("distanceConstraints")) {
        const auto row=item.toObject();
        if (!row.value("enabled").toBool(true)) continue;
        const int id=row["id"].toInt();
        const auto link=std::dynamic_pointer_cast<motion::MotionLinkDistance>(
            system.SearchLink(("DIST_"+std::to_string(id)).c_str()));
        if (!link) throw std::runtime_error("未能找到已装配的定长约束。");
        const size_t offset=channels.size();
        channels.push_back({"distanceConstraints",id,"Length","mm",1,{}});
        channels.push_back({"distanceConstraints",id,"SignedForce","N",1,{}});
        readers.push_back([link,offset](std::vector<ResultChannel>& out) {
            const auto length=(link->GetEndPoint1Abs()-link->GetEndPoint2Abs()).Length();
            out[offset].values.push_back(length);
            out[offset+1].values.push_back(link->Get_react_force().x()*.001);
        });
    }
}

void MarkerRelationHistory::sample()
{
    for (const auto& reader:readers) reader(channels);
}

void MarkerRelationHistory::finish(RigidResult& result)
{
    for (auto& channel:channels) {
        const auto size=result.frames.size()*size_t(channel.components);
        if (channel.values.size()<size) throw std::runtime_error("连接反力与运动结果的时间轴不一致。");
        channel.values.resize(size);
        for (const auto x:channel.values) if (!std::isfinite(x))
            throw std::runtime_error("连接应力或载荷结果无效，请检查连接参数。");
        result.channels.push_back(std::move(channel));
    }
}
} // namespace MotionOcc
