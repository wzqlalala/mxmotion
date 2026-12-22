#pragma once
#pragma execution_character_set("utf-8")

#include "RigidMotion.h"
#include "NativeMotionDocument.h"
#include <array>
#include <cmath>
#include <map>
#include <memory>

namespace MotionOcc {

// 旧版拉索可能仅按显示直径涂色。必须有随本次求解保存的名义应力通道才显示应力。
// 直接刚度截面没有材料应力定义，其网格仍可用于位移显示。
inline bool supportsCableStress(const RigidResult& result,int body,const NativeMotionDocument& doc) {
    if (body>-10000) return true;
    const bool rope=body<=-30000, pulley=!rope && body<=-20000;
    const int id=(rope?-30000:pulley?-20000:-10000)-body;
    const QString type=rope?"tensionCables":pulley?"pulleyCables":"flexibleCables";
    const QString var=rope || pulley?"MaxNominalStress":"MaxEquivalentStress";
    if (!pulley && !rope && doc.entity(type,id).value("sectionMode")=="DirectRigidity") return false;
    for (const auto& c:result.channels) {
        if (c.sourceType==type && c.sourceId==id && c.variable==var && c.components==1 && c.unit=="MPa"
            && c.values.size()==result.frames.size()) return true;
    }
    return false;
}

struct BendSample {
    int id=-1, frame=-1;
    double time=0.,length=0.,curvature=0.,limit=0.,station=0.;
    std::array<double,3> point{};
    bool curved() const {return curvature>1.e-12;}
    bool overLimit() const {return curved() && limit*curvature>1.+1.e-9;}
};

struct BendColumns {
    const ResultChannel* length=nullptr;
    const ResultChannel* curvature=nullptr;
    const ResultChannel* station=nullptr;
    const ResultChannel* point=nullptr;
    const ResultChannel* limit=nullptr;

    bool read(int id,int frame,double time,BendSample& out) const {
        if (frame<0 || !length || !curvature || !station || !point ||
            size_t(frame)>=length->values.size()) return false;
        const auto i=size_t(frame);
        const auto& xyz=point->values;
        out={id,frame,time,length->values[i],curvature->values[i],limit?limit->values[i]:0.,
             station->values[i],{xyz[i*3],xyz[i*3+1],xyz[i*3+2]}};
        return std::isfinite(time) && std::isfinite(out.length) && out.length>0. &&
            std::isfinite(out.curvature) && out.curvature>=0. && std::isfinite(out.limit) &&
            (!limit || out.limit>0.) && std::isfinite(out.station) && out.station>=0. &&
            out.station<=out.length+1.e-6 && std::isfinite(out.point[0]) &&
            std::isfinite(out.point[1]) && std::isfinite(out.point[2]);
    }
};

using BendIndex=std::map<int,BendColumns>;

// 列索引只引用传入结果。在回放、导出和定位中统一检查通道分量、帧数及限值。
inline bool indexBendData(const RigidResult& result,BendIndex& columns,QString& error) {
    columns.clear();
    const auto fail=[&](const QString& msg) {error=msg;columns.clear();return false;};
    for (const auto& c:result.channels) {
        if (c.sourceType!="flexibleCables") continue;
        auto& col=columns[c.sourceId];
        const ResultChannel** target=nullptr;
        if (c.variable=="CenterlineLength") target=&col.length;
        if (c.variable=="PeakCurvature") target=&col.curvature;
        if (c.variable=="BendStation") target=&col.station;
        if (c.variable=="BendPoint") target=&col.point;
        if (c.variable=="MinBendLimit") target=&col.limit;
        if (!target) continue;
        const int n=target==&col.point?3:1;
        if (*target || c.components!=n || c.values.size()!=result.frames.size()*n)
            return fail(QStringLiteral("线缆 %1 的弯曲数据不完整，请重新求解。").arg(c.sourceId));
        *target=&c;
    }
    if (columns.empty()) return fail(QStringLiteral("当前结果没有线缆弯曲数据。"));
    for (const auto& entry:columns) {
        const auto& col=entry.second;
        if (!col.length || !col.curvature || !col.station || !col.point)
            return fail(QStringLiteral("线缆 %1 的结果缺少弯曲数据，请重新求解。").arg(entry.first));
    }
    error.clear();
    return true;
}

// 只在切换结果时扫描全时程。保留每条线缆最早超限的保存帧，以及最小半径第一次出现的保存帧。
class CableBendReview final {
    struct Range { BendSample tightest, first; };
    std::weak_ptr<const RigidResult> owner;
    const ResultChannel* storage=nullptr;
    const void* frameStorage=nullptr;
    QString run;
    const RigidResult* source=nullptr;
    BendIndex index;
    std::map<int,Range> ranges;
    std::size_t frames=0,channels=0;
public:
    bool matches(const RigidResult* r) const {
        return r && source==r && r->channels.data()==storage && r->frames.data()==frameStorage &&
            r->frames.size()==frames && r->channels.size()==channels && r->runId==run;
    }
    bool prepare(const std::shared_ptr<const RigidResult>& result) {
        if (owner.lock()!=result) source=nullptr;
        owner=result;
        return prepareView(result.get());
    }
    // 工作台可直接持有结果对象。每次使用均传当前结果，切换批次时重建索引。
    bool prepareView(const RigidResult* result) {
        if (!result || result->frames.empty()) {
            source=nullptr;index.clear();ranges.clear();
            return false;
        }
        if (matches(result)) return !ranges.empty();
        source=result;
        frameStorage=result->frames.data();
        run=result->runId;
        storage=result->channels.data();
        frames=result->frames.size();channels=result->channels.size();
        ranges.clear();
        QString error;
        if (!indexBendData(*result,index,error)) return false;
        for (const auto& e:index) {
            auto& range=ranges[e.first];
            for (size_t i=0;i<frames;++i) {
                BendSample sample;
                if (!e.second.read(e.first,int(i),result->frames[i].seconds,sample)) {
                    ranges.clear();index.clear();return false;
                }
                if (sample.curved() && sample.curvature>range.tightest.curvature) range.tightest=sample;
                if (sample.overLimit() && range.first.frame<0) range.first=sample;
            }
        }
        return !ranges.empty();
    }

    template<class Allowed,class Visit>
    bool evaluate(int frame,Allowed include,Visit visit,BendSample& tightest,BendSample& first) const {
        const auto result=owner.lock();
        return evaluateView(result.get(),frame,include,visit,tightest,first);
    }

    template<class Allowed,class Visit>
    bool evaluateView(const RigidResult* result,int frame,Allowed include,Visit visit,
                      BendSample& tightest,BendSample& first) const {
        tightest={};first={};
        if (!matches(result) || frame<0 || size_t(frame)>=frames) return false;
        bool any=false;
        for (const auto& e:ranges) {
            if (!include(e.first)) continue;
            const auto& range=e.second;
            BendSample now;
            if (!index.at(e.first).read(e.first,frame,result->frames[frame].seconds,now)) return false;
            if (range.tightest.curvature>tightest.curvature ||
                (range.tightest.curvature==tightest.curvature && range.tightest.frame<tightest.frame))
                tightest=range.tightest;
            if (range.first.frame>=0 && (first.frame<0 || range.first.frame<first.frame)) first=range.first;
            visit(now);
            any=true;
        }
        return any;
    }
};

} // namespace MotionOcc
