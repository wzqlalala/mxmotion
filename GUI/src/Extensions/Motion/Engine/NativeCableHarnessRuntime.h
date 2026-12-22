#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableHarness.h"
#include "RigidMotion.h"
#include "motion/fea/CableHarnessLink.h"
#include "motion/fea/CablePairContact.h"
#include <map>
#include <stdexcept>

namespace MotionOcc {
namespace Harness {

struct Frame {
    std::vector<motion::fea::CableHarnessLinkState> links;
    std::vector<motion::fea::CablePairContactReading> pairs;
};

struct Runtime {
    struct Link {
        std::shared_ptr<motion::fea::CableHarnessLink> value;
        int index; // 0 为分支，其余为夹具的显示序号
        int target, node;
        bool slide;
    };
    struct Pair {
        std::shared_ptr<motion::fea::CablePairContact> value;
        int other, index;
    };
    std::vector<Link> links;
    std::vector<Pair> pairs;

    std::shared_ptr<const Frame> sample() const {
        auto r=std::make_shared<Frame>();
        r->links.reserve(links.size());
        r->pairs.reserve(pairs.size());
        for (const auto& x:links) r->links.push_back(x.value->Sample());
        for (const auto& x:pairs) {
            const auto v=x.value->Sample();
            if (!std::isfinite(v.minGapMm)) throw std::domain_error("找不到可检查的接触段。");
            r->pairs.push_back(v);
        }
        return r;
    }

    // 标量供求解中按需读取。时程只取接受帧，不保存牛顿迭代中的中间状态。
    void registerReadings(motion::MotionSystem& system,int id) const {
        const auto prefix=std::to_string(id)+".";
        for (const auto& x:links) motion::fea::registerCableHarnessOutput(system,x.value,
            prefix+(x.index?"Guide."+std::to_string(x.index):"Branch"));
        for (const auto& x:pairs) motion::fea::registerCablePairOutput(system,x.value,
            prefix+"Pair."+std::to_string(x.index));
    }

    // 位置与力矩基准点、对象编号一并写入归档，读回时不访问编辑中的安装数据。
    void append(int id,const std::vector<const Frame*>& frames,std::vector<ResultChannel>& channels) const {
        if (frames.empty()) return;
        for (const auto* f:frames) if (!f || f->links.size()!=links.size() || f->pairs.size()!=pairs.size())
            throw std::runtime_error("线束结果帧与求解时的连接数量不符。");
        QString suffix;
        auto appendValues=[&](const QString& key,const QString& unit,int size,auto write) {
            ResultChannel c{QStringLiteral("flexibleCables"),id,key+suffix,unit,size,{}};
            c.values.reserve(size*frames.size());
            for (const auto* f:frames) write(c.values,*f);
            channels.push_back(std::move(c));
        };
        auto scalar=[&](const QString& key,const QString& unit,auto get) {
            appendValues(key,unit,1,[&](auto& a,const Frame& f){a.push_back(double(get(f)));});
        };
        auto vector3=[&](const QString& key,const QString& unit,auto get) {
            appendValues(key,unit,3,[&](auto& a,const Frame& f) {
                const auto& v=get(f);
                for (int k=0;k<3;++k) a.push_back(v[k]);
            });
        };
        for (std::size_t i=0;i<links.size();++i) {
            const auto& x=links[i];
            suffix=x.index?QStringLiteral("_%1").arg(x.index):QString();
            const QString prefix=x.index?QStringLiteral("Guide"):QStringLiteral("Branch");
            scalar(prefix+"Target","1",[&](const Frame&){return x.target;});
            scalar(prefix+"Node","1",[&](const Frame&){return x.node+1;});
            vector3(prefix+"Point","mm",[&](const Frame& f){return f.links[i].pointMm;});
            vector3(prefix+"Origin","mm",[&](const Frame& f){return f.links[i].originMm;});
            vector3(prefix+"Force","N",[&](const Frame& f){return f.links[i].forceN;});
            vector3(prefix+"Moment","N·mm",[&](const Frame& f){return f.links[i].torqueNmm;});
            scalar(prefix+"Power","W",[&](const Frame& f){return f.links[i].supportPowerW;});
            scalar(prefix+"CablePower","W",[&](const Frame& f){return f.links[i].cablePowerW;});
            scalar(prefix+"Error","mm",[&](const Frame& f){return f.links[i].positionErrorMm;});
            if (x.slide) {
                vector3("GuideAxis","1",[&](const Frame& f){return f.links[i].axisWorld;});
                scalar("GuideTravel","mm",[&](const Frame& f){return f.links[i].slideMm;});
                scalar("GuideSpeed","mm/s",[&](const Frame& f){return f.links[i].slideSpeedMmS;});
            }
        }
        for (std::size_t i=0;i<pairs.size();++i) {
            suffix=QStringLiteral("_%1").arg(pairs[i].index);
            scalar("PairTarget","1",[&](const Frame&){return pairs[i].other;});
            scalar("PairGap","mm",[&](const Frame& f){return f.pairs[i].minGapMm;});
            vector3("PairPoint","mm",[&](const Frame& f){return f.pairs[i].pointMm;});
            scalar("PairDepth","mm",[&](const Frame& f){return f.pairs[i].depthMm;});
            scalar("PairNormal","N",[&](const Frame& f){return f.pairs[i].normalN;});
            scalar("PairFriction","N",[&](const Frame& f){return f.pairs[i].tangentialN;});
            vector3("PairForce","N",[&](const Frame& f){return f.pairs[i].resultantN;});
            vector3("PairOtherForce","N",[&](const Frame& f){return f.pairs[i].oppositeN;});
            scalar("PairLoss","W",[&](const Frame& f){return f.pairs[i].lossW;});
            scalar("PairEnergy","J",[&](const Frame& f){return f.pairs[i].energyJ;});
            scalar("PairCount","1",[&](const Frame& f){return f.pairs[i].count;});
            scalar("PairSegmentA","1",[&](const Frame& f){return f.pairs[i].segmentA+1;});
            scalar("PairSegmentB","1",[&](const Frame& f){return f.pairs[i].segmentB+1;});
        }
    }
};

inline QString supportKey(int id,int index) {return QStringLiteral("fc_%1_guide_%2").arg(id).arg(index);}

// 输入轴是初装世界方向。转换一次后标架固连于支承，Z 正向决定滑程符号。
inline motion::MotionFrame<> supportFrame(const motion::MotionBody& body,
                                         const motion::MotionVector<>& world,const QJsonObject& g) {
    motion::MotionVector<> axis=motion::VECT_Z;
    if (g.value("mode")=="Slide" && !vector(g.value("axis"),axis))
        throw std::invalid_argument("缺少导向轴。");
    const double r=std::hypot(axis.x(),axis.y());
    const auto dir=r>0.?motion::MotionVector<>(-axis.y()/r,axis.x()/r,0.):motion::VECT_X;
    const auto rot=motion::Q_from_AngAxis(std::atan2(r,axis.z()),dir);
    return motion::MotionFrame<>(body.TransformPointParentToLocal(world),body.GetRot().GetConjugate()*rot);
}

template<class Resolve>
void install(motion::MotionSystem& system,std::vector<NativeFlexibleCableRuntime>& lines,
             const QJsonArray& definitions,const Resolve& resolve) {
    using namespace motion::fea;
    std::map<int,NativeFlexibleCableRuntime*> byId;
    QHash<int,QJsonObject> rows;
    for (auto& rt:lines) byId.emplace(rt.id,&rt);
    for (const auto& v:definitions) {
        const auto row=v.toObject();
        if (active(row)) rows.insert(row.value("id").toInt(-1),row);
    }
    for (auto& rt:lines) {
        const auto row=rows.value(rt.id);
        if (!hasLinks(row)) continue;
        auto data=std::make_shared<Runtime>();
        try {
            const auto br=row.value("harnessBranch").toObject();
            if (!br.isEmpty()) {
                const int target=br.value("mainId").toInt(-1);
                const int node=br.value("mainNode").toInt(-1);
                auto link=CableHarnessLink::Branch(system,rt.line,br.value("end")=="I"?0:elements(row),
                    byId.at(target)->line,node,br.value("mode")=="Weld");
                data->links.push_back({link,0,target,node,false});
            }
            const auto guides=row.value("harnessGuides").toArray();
            if (!guides.isEmpty()) {
                const auto path=installation(row);
                for (int i=0;i<guides.size();++i) {
                    const auto g=guides.at(i).toObject();
                    const int bodyId=g.value("bodyId").toInt(-1), node=g.value("node").toInt(-1);
                    auto body=resolve(bodyId,supportKey(rt.id,i));
                    if (!body) throw std::invalid_argument("找不到导向夹具的支承。");
                    const auto mode=g.value("mode")=="Slide"?CableGuideMode::Slide:
                                    g.value("mode")=="Pivot"?CableGuideMode::Pivot:CableGuideMode::Clamp;
                    auto link=CableHarnessLink::Guide(system,rt.line,node,body,
                        supportFrame(*body,path.nodes.at(node),g),mode);
                    data->links.push_back({link,i+1,bodyId,node,mode==CableGuideMode::Slide});
                }
            }
            int contactIndex=0;
            for (const auto& value:row.value("cableContacts").toArray()) {
                ++contactIndex;
                const auto c=value.toObject();
                if (!active(c)) continue;
                const int other=c.value("otherId").toInt(-1);
                CablePairContactParameters p;
                p.radiusAMm=contactRadiusMm(row);
                p.radiusBMm=contactRadiusMm(rows.value(other));
                p.stiffness_mN_mm=1000.*c.value("stiffness").toDouble();
                p.damping_mNs_mm=1000.*c.value("damping").toDouble();
                p.rampMm=c.value("ramp").toDouble();
                p.mu=c.value("friction").toDouble();
                p.transitionMmS=c.value("transitionSpeed").toDouble(1.);
                data->pairs.push_back({CablePairContact::Install(system,rt.line,byId.at(other)->line,p),other,contactIndex});
            }
            if (!data->links.empty() || !data->pairs.empty()) {
                data->registerReadings(system,rt.id);
                rt.harness=std::move(data);
            }
        } catch (const std::exception& e) {
            throw std::runtime_error((title(row)+QStringLiteral("，")+QString::fromUtf8(e.what())).toStdString());
        }
    }
}
} // namespace Harness
} // namespace MotionOcc
