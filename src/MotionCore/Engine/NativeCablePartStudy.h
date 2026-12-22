#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableStudy.h"
#include "NativeCablePartSnapshot.h"
#include "NativeCableMeshClearance.h"

namespace MotionOcc::CableStudy {
namespace Surface=CableMeshClearance;

struct PartQuery {
    std::shared_ptr<const CablePartSet> source;
    int index=-1;
    std::vector<Surface::Pose> poses;
    const CablePartSnapshot* part() const {
        return source && index>=0 && size_t(index)<source->parts.size()?&source->parts[size_t(index)]:nullptr;
    }
};
inline bool gatherPart(const RigidResult& r,PartQuery& q,QString& error) {
    const auto* part=q.part();
    if (!part || r.frames.empty()) {error="请先求解并选择有三角面的刚性零件。";return false;}
    if (!part->problem.isEmpty()) {error=part->problem;return false;}
    for (const auto& body:r.flexBodies) if (body.bodyId==part->bodyId) {
        error="所选零件随柔性体变形，请选择刚性零件。";return false;
    }
    q.poses.clear();
    q.poses.reserve(r.frames.size());
    for (const auto& f:r.frames) {
        const BodyState* state=nullptr;
        for (const auto& b:f.bodies) if (b.bodyId==part->bodyId) {
            if (state) {error="运动体位姿重复。";return false;}
            state=&b;
        }
        if (!state) {error=QString("缺少 %1 s 时的运动体位姿。").arg(f.seconds,0,'g',9);return false;}
        q.poses.push_back({f.seconds,state->positionMm,state->rotation});
    }
    error.clear();
    return true;
}

// 转动按相邻输出姿态的最短弧，中心线节点与刚体质心按时间线性插值。
// 仅对三角面测距。未给定闭合性和初态内外关系，不把表面距离当作穿透深度。
inline Inspection inspectPart(const Path& cable,const PartQuery& q,double threshold,bool complete) {
    Inspection report;
    const auto* part=q.part();
    if (!part || cable.frames.empty()) {report.result.reason="请先选择有结果的线缆和刚性零件。";return report;}
    report.a=cable.id;
    report.firstName=cable.name;
    report.b=-1;
    report.surface=true;
    report.targetBody=part->bodyId;
    report.targetPart=part->partId;
    report.targetBodyName=part->bodyName;
    report.secondName=part->name;
    report.triangleCount=part->triangles.size()/3;
    report.run=cable.run;
    report.from=cable.frames.front().seconds;report.to=cable.frames.back().seconds;
    report.keyA=cable.identity;
    report.keyB=QJsonDocument(QJsonArray{part->bodyId,part->partId,part->bodyName,part->name}).toJson(QJsonDocument::Compact);
    report.complete=complete;
    report.circumscribed=cable.circumscribed;
    report.sizeA=cable.sizeNote();
    report.options=Surface::surfaceOptions(threshold);
    Gap::SavedClearances<Surface::Witness> trace;
    const auto raw=Surface::checkAndSample(cable.frames,part->nodes,part->triangles,q.poses,trace,report.options);
    const auto witness=[](const Surface::Witness& in) {
        Gap::Witness p;
        p.valid=in.valid;p.frame=in.frame;p.seconds=in.seconds;p.gapMm=in.gapMm;
        p.segmentA=in.segment;p.segmentB=in.triangle;p.u=in.u;
        p.pointA=in.pointA;p.pointB=in.pointB;p.radiusA=in.radiusMm;p.radiusB=0.;
        return p;
    };
    report.sampled.work=trace.work;
    report.sampled.reason=trace.reason;
    report.sampled.frames.reserve(trace.frames.size());
    for (const auto& q:trace.frames) report.sampled.frames.push_back(witness(q));
    auto& out=report.result;
    out.status=raw.status;out.reason=raw.reason;
    out.minimum=witness(raw.minimum);out.first=witness(raw.first);
    out.lowerMm=raw.lowerMm;out.firstLowerS=raw.firstLowerS;
    out.minimumResolved=raw.minimumResolved;out.firstResolved=raw.firstResolved;
    out.budgetExhausted=raw.budgetExhausted;
    out.work=raw.work;out.evaluations=raw.evaluations;
    report.baryMin=raw.minimum.barycentric;report.baryFirst=raw.first.barycentric;
    return report;
}

inline bool exportPartInspection(const QString& file,const Inspection& current,QString& error,
                                 const Inspection* base=nullptr) {
    if (base && !gapComparable(*base,current,error)) return false;
    if (!current.surface || !current.result.minimum.valid) {error="未找到可导出的零件表面净距。";return false;}
    TableWriter out(file,error);
    if (!out.start("方案,求解批次,起始(s),终止(s),结果范围,线缆编号,线缆,运动体编号,运动体,零件编号,零件,检查模型,阈值(mm),判定,事件,时间(s),左帧,表面净距(mm),净距下界(mm),首次时刻下界(s),截面半径(mm),线段,段内参数,三角面,重心坐标A,重心坐标B,重心坐标C,中心线X(mm),中心线Y(mm),中心线Z(mm),线缆表面X(mm),线缆表面Y(mm),线缆表面Z(mm),零件表面X(mm),零件表面Y(mm),零件表面Z(mm),最小值已收敛,首次时刻已收敛,说明")) return false;
    auto emitCase=[&](const Inspection& d,const QString& scenario) {
        const auto& r=d.result;
        auto row=[&](const QString& title,const Gap::Witness& p,const Gap::Vec& bary) {
            Gap::Vec a,b;
            const bool normal=surfacePoints(p,a,b);
            QString note="三角面距离，质心及线缆节点线性插值，姿态沿最短弧插值，未判断实体内外";
            if (!normal) note+="。中心线与面重合，线缆表面位置不唯一";
            if (r.reason && *r.reason) note+="。"+QString::fromUtf8(r.reason);
            return out.row({scenario,quoted(d.run),number(d.from),number(d.to),d.complete?"全程":"仅保留时段",
                QString::number(d.a),quoted(d.firstName),QString::number(d.targetBody),quoted(d.targetBodyName),
                QString::number(d.targetPart),quoted(d.secondName),d.sizeA.isEmpty() ?
                (d.circumscribed?QStringLiteral("外接圆折线与三角面"):QStringLiteral("圆截面折线与三角面")) :
                quoted("圆截面折线与三角面，"+d.sizeA),
                number(d.options.thresholdMm),d.status(),title,number(p.seconds),QString::number(p.frame+1),number(p.gapMm),
                std::isfinite(r.lowerMm)?number(r.lowerMm):QString(),std::isfinite(r.firstLowerS)?number(r.firstLowerS):QString(),
                number(p.radiusA),QString::number(p.segmentA+1),number(p.u),QString::number(p.segmentB+1),xyz(bary).join(','),
                xyz(p.pointA).join(','),normal?xyz(a).join(','):",,",xyz(p.pointB).join(','),
                r.minimumResolved?"是":"否",r.firstResolved?"是":"否",quoted(note)});
        };
        if (!row(r.minimumResolved?"最小表面净距":"已查最小值",r.minimum,d.baryMin)) return false;
        return !r.first.valid || row(r.firstResolved?"首次达到阈值":"已发现达到阈值",r.first,d.baryFirst);
    };
    return (!base || emitCase(*base,"基准")) && emitCase(current,"当前") && out.finish();
}
} // namespace MotionOcc::CableStudy
