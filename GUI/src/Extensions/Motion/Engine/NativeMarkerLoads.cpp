#include "NativeMarkerLoads.h"
#include "NativeMeasuredExpression.h"
#include "NativeLoadDependencies.h"
#include "NativeMarkerAngles.h"
#include "NativeSignalTable.h"
#include <limits>
#include "NativeMotionRuntime.h"
#include <motion/physics/LoadContainer.h>
#include <motion/physics/LoadsBody.h>
#include <motion/physics/Marker.h>
#include <array>
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
namespace {
using Body=motion::MotionBody;
using V=motion::MotionVector<>;
using Q=motion::MotionQuaternion<>;
using Bodies=std::vector<std::shared_ptr<Body>>;
using Loadables=std::vector<std::shared_ptr<motion::MotionLoadable>>;

struct FrameState {
    V p{0,0,0},v{0,0,0},omega{0,0,0};
    Q q=motion::QUNIT;
    V velocityAt(const V& point) const {return v+Vcross(omega,point-p);}
};
struct Mounted {
    int owner=-1;
    std::shared_ptr<motion::MotionMarker> ref;
};
struct Measurement {
    int i=-1,j=-1,axis=-1,frame=-1;
    char type='D';
    int source=-1;
    bool reaction=false;
    int index=0;
    mutable double acceptedAngle=std::numeric_limits<double>::quiet_NaN();
};
struct SourceFrame {
    int point=-1,axes=-1;
    bool axial=false,singleEnded=false;
};
struct Function {
    int owner=0,output=0;
    NativeMeasuredExpression expression;
    std::shared_ptr<NativeSignalTable> table;
    std::vector<Measurement> inputs;
    Function(const QString& s,int count):expression(s,count) {}
};
struct PairWrench {
    V force{0,0,0},moment{0,0,0},localForce{0,0,0},localMoment{0,0,0};
    double power=0.;
};

// 一条定义只建立一个作用反作用力元。试算的刚体、参考轴和测量点取自同一状态向量。
struct MarkerLoad final:motion::MotionLoadCustomMultiple {
    int id=-1,action=-1,reaction=-1,axes=-1;
    bool axial=false,actionOnly=false;
    double seconds=0.;
    Bodies bodies;
    std::vector<int> offsets;
    std::vector<Mounted> mounting;
    std::vector<SourceFrame> sourceFrames;
    std::vector<Function> program;
    MarkerLoad(Loadables& active,const Bodies& all,const std::vector<int>& index)
        :motion::MotionLoadCustomMultiple(active),bodies(all),offsets(index) {}
    motion::MotionObj* Clone() const override {
        auto* clone=new MarkerLoad(*this);
        clone->jacobians=nullptr;
        return clone;
    }
    void Update(double time) override {
        seconds=time;
        motion::MotionLoadCustomMultiple::Update(time);
    }
    bool IsStiff() override {return true;}
    void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,const motion::MotionVectorDynamic<>&,double) override {}
    void ComputeQ(motion::MotionState* x,motion::MotionStateDelta* w) override {evaluate(x,w,true);}
    PairWrench evaluate(motion::MotionState* x,motion::MotionStateDelta* w,bool assemble) {
        std::vector<FrameState> pose(bodies.size()),marks(mounting.size());
        for (size_t k=0;k<pose.size();++k) {
            const auto& b=bodies[k];
            auto& p=pose[k];
            const int slot=offsets[k],base=7*slot;
            if (slot>=0 && x) {
                p.p=V((*x)[base],(*x)[base+1],(*x)[base+2]);
                p.q=Q((*x)[base+3],(*x)[base+4],(*x)[base+5],(*x)[base+6]);
                p.q.Normalize();
            } else {p.p=b->GetPos();p.q=b->GetRot();}
            if (slot>=0 && w) {
                const int a=slot*6;
                p.v=V((*w)[a],(*w)[a+1],(*w)[a+2]);
                p.omega=p.q.Rotate(V((*w)[a+3],(*w)[a+4],(*w)[a+5]));
            } else if (slot>=0) {p.v=b->GetPos_dt();p.omega=p.q.Rotate(b->GetWvel_loc());}
        }
        for (size_t k=0;k<marks.size();++k) {
            const auto& m=mounting[k];
            const auto& body=pose[m.owner];
            auto& f=marks[k];
            // 标记点完整姿态在装配后回填。每次从当前局部标架合成试算位姿，
            // 避免仅按初始法向构造时丢失参考轴的绕转角。
            const auto& local=m.ref->GetCoord();
            f.p=body.p+body.q.Rotate(local.pos);
            f.q=body.q*local.rot;
            f.v=body.velocityAt(f.p);
            f.omega=body.omega;
        }
        const FrameState world;
        const auto marker=[&](int k)->const FrameState& {return k<0?world:marks.at(size_t(k));};
        std::vector<std::array<double,6>> state(sourceFrames.size(),std::array<double,6>{});
        const auto sample=[&](const Measurement& def) {
            if (def.source>=0) {
                const auto& ref=sourceFrames[size_t(def.source)];
                if (ref.singleEnded && def.reaction) return 0.;
                const auto& values=state[size_t(def.source)];
                const int k=def.type=='T'?3:0;
                const auto sign=def.reaction?-1.:1.;
                if (!ref.axial && ref.axes==def.axis && def.index!=3) return sign*values[k+def.index];
                V worldValue;
                if (ref.axial) {
                    const auto d=marker(ref.point).p-marker(ref.axes).p;
                    if (d.Length()<=1.e-10) throw std::runtime_error("被测量的两点力端点重合，请检查初始间距。");
                    worldValue=d*(values[2]/d.Length());
                } else {
                    worldValue=marker(ref.axes).q.Rotate(V(values[k],values[k+1],values[k+2]));
                }
                if (def.index==3) return worldValue.Length();
                const auto local=marker(def.axis).q.RotateBack(worldValue);
                return sign*(def.index==0?local.x():def.index==1?local.y():local.z());
            }
            const auto& i=marker(def.i);
            const auto& j=marker(def.j);
            if (def.type=='A') {
                const auto value=markerProjectedAngle(i.q,j.q,def.index,def.acceptedAngle);
                if (!assemble) def.acceptedAngle=value;
                return value;
            }
            const auto d=i.p-j.p;
            V measured=d;
            if (def.type=='V') measured=i.v-j.v-Vcross(marker(def.frame).omega,d);
            if (def.type=='W') measured=i.omega-j.omega;
            if (def.index==4) {
                if (!(d.Length()>1.e-10)) throw std::runtime_error("两点重合，无法测量分离速度。");
                return d.Dot(measured)/d.Length();
            }
            if (def.index==3) return measured.Length();
            const auto local=marker(def.axis).q.RotateBack(measured);
            return def.index==0?local.x():def.index==1?local.y():local.z();
        };
        for (const auto& f:program) {
            NativeMeasuredExpression::Values samples{};
            for (size_t k=0;k<f.inputs.size();++k) samples[k]=sample(f.inputs[k]);
            const double value=f.expression.evaluate(seconds,samples);
            auto& output=state[size_t(f.owner)][f.output];
            output=f.table?f.table->value(seconds,value):value;
            if (!std::isfinite(output)) throw std::runtime_error("标记载荷在当前时刻或位置出现无效数值。");
        }
        const auto& loads=state.front();
        const auto& rotation=marker(axes).q;
        PairWrench out;
        out.localForce=V(loads[0],loads[1],loads[2]);
        out.localMoment=V(loads[3],loads[4],loads[5]);
        out.force=rotation.Rotate(out.localForce);
        out.moment=rotation.Rotate(out.localMoment);
        const auto& i=marker(action);
        const auto& j=pose[reaction];
        if (axial) {
            const auto delta=i.p-marker(axes).p;
            if (!(delta.Length()>1.e-10)) throw std::runtime_error("两点反馈力的端点重合，请检查初始间距或行程。");
            out.force=delta*(loads[2]/delta.Length());
            out.localForce=rotation.RotateBack(out.force);
        }
        out.power=actionOnly?(out.force.Dot(i.v)+out.moment.Dot(i.omega))*.001:
            (out.force.Dot(i.v-j.velocityAt(i.p))+out.moment.Dot(i.omega-j.omega))*.001;
        if (assemble) {
            load_Q.setZero();
            const auto put=[&](int body,double sign) {
                const int index=offsets[body];
                if (index<0) return;
                const auto& p=pose[body];
                const V moment=p.q.RotateBack(out.moment+Vcross(i.p-p.p,out.force));
                const double scale=1000.*sign;
                load_Q.segment(6*index,3)=out.force.eigen()*scale;
                load_Q.segment(6*index+3,3)=moment.eigen()*scale;
            };
            put(mounting[action].owner,1.);
            if (!actionOnly) put(reaction,-1.);
        }
        return out;
    }
};
} // namespace

void installMarkerLoads(NativeMotionSystem& system,const NativeMotionDocument& doc)
{
    const NativeLoadDependencies graph(doc.collection("markerLoads"));
    auto container=motion_types::make_shared<motion::MotionLoadContainer>();
    for (const auto& entry:doc.collection("markerLoads")) {
        const auto o=entry.toObject();
        if (!o["enabled"].toBool(true)) continue;
        Bodies bodies;
        Loadables active;
        std::vector<int> slotsByBody;
        QMap<int,int> ids;
        std::vector<Mounted> mounting;
        const auto addBody=[&](int id) {
            const auto b=system.SearchBody(id<0?"ground":std::to_string(id).c_str());
            if (!b) throw std::runtime_error("标记载荷的安装端和测量点须位于有效刚体上。");
            for (int k=0;k<int(bodies.size());++k) if (bodies[k]==b) return k;
            bodies.push_back(b);
            slotsByBody.push_back(b->GetBodyFixed()?-1:int(active.size()));
            if (!b->GetBodyFixed()) active.push_back(b);
            return int(bodies.size()-1);
        };
        const auto addMarker=[&](int id) {
            if (id<0) return -1;
            if (ids.contains(id)) return ids[id];
            const auto d=doc.entity("markers",id);
            const auto ref=system.SearchMarker(("UM_"+std::to_string(id)).c_str());
            if (d.isEmpty() || !ref) throw std::runtime_error("找不到载荷或测量所引用的标记点。");
            const int k=addBody(d["bodyId"].toInt(-1));
            if (ref->GetBody()!=bodies[k].get()) throw std::runtime_error("载荷标记点与所属运动体不一致。");
            const int index=int(mounting.size());
            ids.insert(id,index);
            mounting.push_back({k,ref});
            return index;
        };
        const int a=addMarker(o["markerIId"].toInt(-1));
        const int b=addBody(o["baseBodyId"].toInt(-1));
        const int axes=addMarker(o["axisMarkerId"].toInt(-1));
        if (a<0 || mounting[a].owner==b || active.empty())
            throw std::runtime_error("请检查载荷作用点、反作用体及其可动状态。");
        std::vector<SourceFrame> sourceFrames;
        std::vector<Function> program;
        QHash<int,int> slotsByLoad;
        auto sourceSlot=[&](int id) {
            if (slotsByLoad.contains(id)) return slotsByLoad.value(id);
            const int slot=int(sourceFrames.size());
            slotsByLoad.insert(id,slot);
            const auto source=doc.entity("markerLoads",id);
            const bool single=source["singleForce"].toBool();
            const bool one=source["actionOnly"].toBool();
            sourceFrames.push_back({addMarker(source["markerIId"].toInt(-1)),addMarker(source["axisMarkerId"].toInt(-1)),
                                    single && !one,one});
            return slot;
        };
        const int ownId=o["id"].toInt();
        sourceSlot(ownId);
        for (int node:graph.program(ownId)) {
            const auto& source=graph.owner(node);
            const auto c=source["components"].toArray().at(node%6).toObject();
            auto table=c["tableFunction"].toObject();
            Function f(table.isEmpty()?c["expression"].toString():table["abscissa"].toString(),c["inputs"].toArray().size());
            f.owner=sourceSlot(source["id"].toInt());
            f.output=node%6;
            if (!table.isEmpty()) {
                // 横坐标由多测量表达式统一计算，曲线只负责插值和层值。
                table["abscissa"]="x";
                f.table=std::make_shared<NativeSignalTable>(doc,table);
            }
            for (const auto& v:c["inputs"].toArray()) {
                const auto def=v.toObject();
                const auto name=def["variable"].toString();
                Measurement m;
                m.i=addMarker(def["markerIId"].toInt(-1));
                m.j=addMarker(def["markerJId"].toInt(-1));
                m.axis=addMarker(def["axisMarkerId"].toInt(-1));
                m.frame=addMarker(def["frameMarkerId"].toInt(-1));
                if (NativeLoadDependencies::isLoad(name)) {
                    m.source=sourceSlot(def["sourceId"].toInt(-1));
                    m.reaction=def["reaction"].toBool();
                } else if (name.size()!=2 || m.i<0) throw std::runtime_error("载荷测量定义无效。");
                m.type=name.front().toLatin1();
                m.index=name=="VR"?4:QStringLiteral("XYZM").indexOf(name.back());
                if (m.index<0) throw std::runtime_error("测量方向无效。");
                f.inputs.push_back(m);
            }
            program.push_back(std::move(f));
        }
        auto load=motion_types::make_shared<MarkerLoad>(active,bodies,slotsByBody);
        load->action=a;load->reaction=b;load->axes=axes;
        load->actionOnly=o["actionOnly"].toBool();
        load->axial=o["singleForce"].toBool() && !load->actionOnly;
        load->mounting=std::move(mounting);
        load->program=std::move(program);
        load->sourceFrames=std::move(sourceFrames);
        load->id=o["id"].toInt();
        load->SetNameString("VECLOAD_"+std::to_string(load->id));
        container->Add(load);
    }
    if (!container->GetLoadList().empty()) system.Add(container);
}

void registerMarkerLoadResults(NativeMotionSystem& system,const NativeMotionDocument& doc,
    std::vector<ResultChannel>& channels,
    std::vector<std::function<void(std::vector<ResultChannel>&)>>& readers)
{
    QSet<int> expected;
    for (const auto& value:doc.collection("markerLoads")) {
        const auto row=value.toObject();
        if (row["enabled"].toBool(true)) expected.insert(row["id"].toInt());
    }
    if (expected.isEmpty()) return;
    for (const auto& item:system.Get_otherphysicslist()) {
        auto container=std::dynamic_pointer_cast<motion::MotionLoadContainer>(item);
        if (!container) continue;
        for (const auto& entry:container->GetLoadList()) {
            auto load=std::dynamic_pointer_cast<MarkerLoad>(entry);
            if (!load) continue;
            if (!expected.remove(load->id)) throw std::runtime_error("标记载荷装配重复。");
            const auto start=channels.size();
            for (auto name:{"ForceI","ForceJ","TorqueI","TorqueJ","ReferenceForce","ReferenceTorque"})
                channels.push_back({"markerLoads",load->id,name,QString(name).contains("Force")?"N":"N·mm",3,{}});
            channels.push_back({"markerLoads",load->id,"Power","W",1,{}});
            readers.push_back([load,start](std::vector<ResultChannel>& dest) {
                const auto w=load->evaluate(nullptr,nullptr,false);
                int n=0;
                for (const auto& v:std::array<V,6>{{w.force,load->actionOnly?V(0,0,0):-w.force,w.moment,load->actionOnly?V(0,0,0):-w.moment,w.localForce,w.localMoment}}) {
                    auto& series=dest[start+n++].values;
                    series.insert(series.end(),{v.x(),v.y(),v.z()});
                }
                dest[start+6].values.push_back(w.power);
            });
        }
    }
    if (!expected.isEmpty()) throw std::runtime_error("部分标记载荷未接入求解或结果采样。");
}
} // namespace MotionOcc
