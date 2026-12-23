#include "NativePlantOutputs.h"
#include "NativeMarkerAngles.h"
#include "NativeSignalTable.h"
#include "NativeMotionRuntime.h"
#include <algorithm>
#include <limits>
#include <map>
#include <tuple>

namespace MotionOcc {
namespace {
using V=motion::MotionVector<>;
using Q=motion::Quaternion;

V xyz(const motion::MotionVec3& v) {return V(v.x,v.y,v.z);}
double component(const V& v,int index)
{
    if (index<0 || index>2) throw std::runtime_error("系统输出分量无效。");
    return index==0?v.x():index==1?v.y():v.z();
}

struct MarkerFrame {
    V p{0,0,0},v{0,0,0},a{0,0,0},w{0,0,0},dw{0,0,0};
    Q q=motion::QUNIT;
};
struct MarkerSamples {
    const motion::marker_history* history=nullptr;
    MarkerSamples(const NativeMotionSystem& system,int id)
    {
        if (id<0) return;
        const auto it=system.marker_results.find("UM_"+std::to_string(id));
        if (it==system.marker_results.end()) throw std::runtime_error("系统输出缺少标记点时程。");
        history=&it->second;
    }
    MarkerFrame at(size_t k,double time) const
    {
        if (!history) return {};
        const auto& data=history->data;
        if (k>=data.size() || std::abs(data[k].time-time)>1.e-8*std::max(1.,std::abs(time)))
            throw std::runtime_error("系统输出与标记点的采样时刻不一致。");
        const auto& s=data[k].kinematic;
        return {xyz(s.pos),xyz(s.vel),xyz(s.acc),xyz(s.rvel),xyz(s.racc),s.rpos};
    }
};

V triple(const ResultChannel& c,size_t k) {
    return V(c.values[3*k],c.values[3*k+1],c.values[3*k+2]);
}
}

void appendPlantOutputs(const NativeMotionSystem& system,const NativeMotionDocument& document,RigidResult& result)
{
    const auto outputs=document.collection("plantOutputs");
    if (outputs.isEmpty()) return;
    const auto frames=result.frames.size();
    if (frames*size_t(outputs.size())>32000000) throw std::runtime_error("系统输出数据过多，请减少端口或输出帧。");
    using Key=std::tuple<QString,int,QString>;
    std::map<Key,size_t> index;
    for (size_t n=0;n<result.channels.size();++n) {
        const auto& c=result.channels[n];
        index.emplace(Key{c.sourceType,c.sourceId,c.variable},n);
    }
    const auto get=[&](const QString& type,int id,const QString& variable,int width)->const ResultChannel& {
        const auto it=index.find(Key{type,id,variable});
        if (it==index.end()) throw std::runtime_error("系统输出的来源未启用或缺少通道。");
        const auto& c=result.channels[it->second];
        if (c.components!=width || c.values.size()!=frames*size_t(width))
            throw std::runtime_error("系统输出所需的分量或帧数不完整。");
        return c;
    };
    for (const auto& entry:outputs) {
        const auto row=entry.toObject();
        if (!row["enabled"].toBool(true)) continue;
        const auto q=row["quantity"].toString();
        const int target=row["targetId"].toInt(-1);
        ResultChannel out{"plantOutputs",row["id"].toInt(),"Value",row["unit"].toString(),1,{}};
        out.values.reserve(frames);
        const MarkerSamples axes(system,row["axisMarkerId"].toInt(-1));
        std::unique_ptr<NativeSignalTable> table;
        if (row.contains("tableFunction")) table=std::make_unique<NativeSignalTable>(document,row["tableFunction"].toObject());
        if (q=="DIF" || q=="DIF1") {
            const bool force=document.entity("springs",target)["axialState"].toObject()["quantity"]=="Force";
            const auto measure=force?(q=="DIF"?"ForceState":"ForceStateRate"):(q=="DIF"?"StateLength":"StateRate");
            out.values=get("springs",target,measure,1).values;
        } else if (q=="Force" || q=="Torque") {
            const auto type=row["targetType"].toString(),end=row["end"].toString();
            const bool joint=type=="joints";
            const int axis=row["component"].toInt(-1);
            const auto& c=get(type,target,joint?"Reaction"+q:q+end,3);
            const bool transport=joint && end=="I" && q=="Torque";
            const auto* force=transport?&get(type,target,"ReactionForce",3):nullptr;
            const auto* i=transport?&get(type,target,"Position",3):nullptr;
            const auto* j=transport?&get(type,target,"PositionJ",3):nullptr;
            for (size_t k=0;k<frames;++k) {
                auto v=triple(c,k);
                if (joint && end=="I") v=-v;
                // 反力矩在 J 点记录，换到 I 点时须加入反力的力臂项。
                if (transport) v+=Vcross(triple(*j,k)-triple(*i,k),-triple(*force,k));
                out.values.push_back(component(axes.at(k,result.frames[k].seconds).q.RotateBack(v),axis));
            }
        } else {
            const MarkerSamples i(system,row["markerIId"].toInt(-1));
            const MarkerSamples j(system,row["markerJId"].toInt(-1));
            const MarkerSamples frame(system,row["frameMarkerId"].toInt(-1));
            const int axis=QStringLiteral("XYZ").indexOf(q.right(1));
            double previous=std::numeric_limits<double>::quiet_NaN();
            for (size_t k=0;k<frames;++k) {
                const auto t=result.frames[k].seconds;
                const auto a=i.at(k,t),b=j.at(k,t);
                const auto d=a.p-b.p;
                double value=0;
                if (q=="Time") value=t;
                else if (q=="THETA")
                    value=std::acos(std::clamp((b.q.GetConjugate()*a.q).Rotate(V(0,0,1)).z(),-1.,1.));
                else if (q=="AX" || q=="AY" || q=="AZ") {
                    value=markerProjectedAngle(a.q,b.q,axis,previous);
                    previous=value;
                } else if (q=="VR") {
                    if (!(d.Length()>1.e-12)) throw std::runtime_error("两点重合，无法得到系统输出的分离速度。");
                    value=d.Dot(a.v-b.v)/d.Length();
                } else {
                    V v=d;
                    if (q.startsWith("V")) v=a.v-b.v-Vcross(frame.at(k,t).w,d);
                    else if (q.startsWith("ACC")) v=a.a-b.a;
                    else if (q.startsWith("WDT")) v=a.dw-b.dw;
                    else if (q.startsWith("W")) v=a.w-b.w;
                    value=q.endsWith('M')?v.Length():component(axes.at(k,t).q.RotateBack(v),axis);
                }
                if (!std::isfinite(value)) throw std::runtime_error("系统输出无有效数值，请检查状态与单位。");
                out.values.push_back(table?table->value(t,value):value);
            }
        }
        result.channels.push_back(std::move(out));
    }
}
} // namespace MotionOcc
