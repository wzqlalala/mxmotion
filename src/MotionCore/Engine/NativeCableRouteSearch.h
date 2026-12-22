#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCableRoute.h"
#include "motion/fea/CableRouteSearch.h"

namespace MotionOcc::CableRoute {
struct Proposal {
    QJsonObject row;
    Review initial,result;
    QString issue;
    int visited=0,checked=0;
    bool cancelled=false;
    bool available() const {return issue.isEmpty() && !cancelled && !row.isEmpty();}
};


inline Proposal optimize(const QJsonObject& row,const Space& space,const Limits& limits,const std::atomic_bool* stop=nullptr) {
    Proposal out;
    if (row.isEmpty()) {out.issue=QStringLiteral("请先打开柔性线缆。");return out;}
    const auto original=controls(row);
    if (original.size()>258) {out.issue=QStringLiteral("请将中间点减至 256 个以内再优化。");return out;}
    out.issue=controlIssue(original);
    if (!out.issue.isEmpty()) return out;
    const auto toDocument=[&](const Core::Knots& points) {
        Knots routed;
        for (const auto& point:points) {
            if (point.source<0) routed.push_back(freePoint(point.p));
            else routed.push_back({point.p,original.at(point.source+1).record});
        }
        return replaceControls(row,routed);
    };
    const auto result=Core::optimize(definition(row),space,limits,stop,[&](const Core::Knots& k){
        return cableAnalysisIssue(toDocument(k)).isEmpty();
    });
    out.initial=Review(result.initial);
    out.result=Review(result.result);
    out.checked=result.checked;
    out.visited=result.visited;
    using Code=Core::Outcome;
    switch (result.outcome) {
    case Code::Improved:out.row=toDocument(result.points);break;
    case Code::Same:out.issue=QStringLiteral("当前路径符合要求，未找到更优路径。");break;
    case Code::Cancelled:out.issue=QStringLiteral("已停止搜索。");out.cancelled=true;break;
    case Code::Length:out.issue=QStringLiteral("必经点间直线距离之和为 %1 mm，超出线长上限。")
        .arg(result.requiredLengthMm,0,'g',7);break;
    case Code::NoPath:out.issue=limits.maximumLengthMm>0.
        ?QStringLiteral("未找到同时满足线长、净距和弯曲要求的路径。")
        :QStringLiteral("未找到满足净距和弯曲要求的路径。请检查必经点或调整避让范围。");break;
    case Code::Coincident:out.issue=QStringLiteral("有两个连续必经点重合，请检查端点和夹具。");break;
    case Code::Limits:out.issue=QStringLiteral("请检查线长上限、净距和弯曲下限。");break;
    case Code::Obstacles:out.issue=QStringLiteral("避让零件未准备好。");break;
    case Code::Points:out.issue=QStringLiteral("请检查端点和路径点。");break;
    case Code::Section:out.issue=QStringLiteral("请先指定有效的检查外径。");break;
    case Code::Blocked:{
        const int i=result.blocked;
        const auto name=i==0?QStringLiteral("首端"):i+1==int(original.size())?QStringLiteral("末端"):
            QStringLiteral("路径点 %1").arg(i);
        out.issue=QStringLiteral("%1受阻，请调整位置或避让零件。").arg(name);
        break;
    }
    }
    return out;
}
} // namespace MotionOcc::CableRoute
