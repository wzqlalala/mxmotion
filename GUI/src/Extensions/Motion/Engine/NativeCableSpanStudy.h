#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableStudy.h"
#include <map>

namespace MotionOcc::CableStudy {

// 只采用求解时已挂接的安装位置，不把未夹持的路径控制点当作固定的材料点。
struct SpanChannels {
    struct Mount {
        int index=0;
        const ResultChannel* point=nullptr;
        const ResultChannel* station=nullptr;
        double fromI=0.;
    };
    std::vector<Mount> mounts;
    std::vector<LengthSpan> spans;
};

inline bool readSpanChannels(const RigidResult& result,int id,SpanChannels& out,QString& error)
{
    out={};error.clear();
    auto fail=[&](const QString& why){error=why;return false;};
    if (result.frames.empty()) return fail("当前没有可用的线缆结果。");
    const auto validMm=[&](const ResultChannel& c,int count) {
        return c.components==count && c.unit=="mm" && c.values.size()==result.frames.size()*size_t(count) &&
               std::all_of(c.values.begin(),c.values.end(),[&](double v){
                   return std::isfinite(v) && (count!=1 || c.values.front()==v);
               });
    };
    std::map<int,SpanChannels::Mount> byPoint;
    const ResultChannel* rest=nullptr;
    constexpr int endOrder=std::numeric_limits<int>::max();
    for (const auto& c:result.channels) {
        if (c.sourceType!="flexibleCables" || c.sourceId!=id) continue;
        const auto& key=c.variable;
        if (key=="ReferenceLength") {
            if (rest || !validMm(c,1) || !(c.values.front()>0.))
                return fail("原长记录重复或无效，请重新求解。");
            rest=&c;
            continue;
        }
        const bool point=key.startsWith("ClampPoint");
        if (!point && !key.startsWith("MaterialStation")) continue;
        int index=0;
        if (key=="ClampPointJ") index=-1;
        else if (key!="ClampPointI") {
            const QString prefix=point?"ClampPoint_":"MaterialStation_";
            const auto suffix=key.mid(prefix.size());
            bool ok=false;
            index=suffix.toInt(&ok);
            if (!key.startsWith(prefix) || !ok || index<1 || index>=endOrder || suffix!=QString::number(index))
                return fail("夹具编号无效，请重新求解。");
        }
        auto& mount=byPoint[index<0?endOrder:index];
        mount.index=index;
        auto& dest=point?mount.point:mount.station;
        if (dest || !validMm(c,point?3:1))
            return fail("夹具位置或材料位置记录重复、缺帧或无效，请重新求解。");
        dest=&c;
    }
    if (!rest) return fail("当前结果缺少无应力原长，请重新求解。");
    SpanChannels collected;
    const double total=rest->values.front();
    for (auto& pair:byPoint) {
        auto& m=pair.second;
        if (!m.point || (m.index>0 && !m.station))
            return fail("夹具位置与材料位置不配套，请重新求解。");
        m.fromI=m.index<0?total:m.index==0?0.:m.station->values.front();
        if (m.index>0 && (!(m.fromI>0.) || !(m.fromI<total)))
            return fail("中间夹具的材料位置超出原长。");
        if (!collected.mounts.empty()) {
            const auto& prev=collected.mounts.back();
            if (!(m.fromI>prev.fromI)) return fail("沿线材料位置顺序无效，请重新求解。");
            collected.spans.push_back({prev.index,m.index,prev.fromI,m.fromI});
        }
        collected.mounts.push_back(m);
    }
    if (collected.spans.empty())
        return fail("需要至少两个安装点。自由端和未夹持的路径点不计。");
    out=std::move(collected);
    return true;
}

inline bool captureSpan(const RigidResult& result,const NativeMotionDocument& doc,int id,
                        const SpanChannels& channels,const QString& selection,Snapshot& output,QString& error)
{
    output={};error.clear();
    auto fail=[&](const QString& why){error=why;return false;};
    if (channels.spans.empty() || channels.mounts.size()!=channels.spans.size()+1)
        return fail("请选择有效区段。");
    // 共用线缆身份、工况、时刻和批次校验。新值完全由本批次材料位置及两夹具的世界坐标计算。
    Snapshot s;
    if (!capture(result,doc,id,"CenterlineLength",s,error)) return false;
    auto& trace=s.trace;
    if (trace.unit!="mm") return fail("中心线长度单位无效，请重新求解。");
    trace.variable="SpanAllowance";
    s.key="SpanAllowance";
    s.title="夹具间余量";
    s.spans=channels.spans;
    s.peak=-1;
    s.locations.reserve(trace.frames.size());
    s.spanFrames.reserve(trace.frames.size());
    std::vector<int> choices;
    for (size_t i=0;i<s.spans.size();++i) {
        const auto& span=s.spans[i];
        if (selection!="all" && selection!=span.key()) continue;
        choices.push_back(int(i));
        s.spanSelection+=span.key()+";";
    }
    if (choices.empty()) return fail("所选区段已变化，请重新选择。");
    s.title+="  "+(choices.size()>1?QStringLiteral("逐帧最小"):s.spans[choices.front()].name());
    const auto pt=[&](int idx,size_t frame)->Gap::Vec {
        const auto& v=channels.mounts[size_t(idx)].point->values;
        return {v[3*frame],v[3*frame+1],v[3*frame+2]};
    };
    for (size_t i=0;i<trace.frames.size();++i) {
        double best=std::numeric_limits<double>::infinity();
        Gap::Vec start{};
        SpanSample sample;
        for (int k:choices) {
            const auto a=pt(k,i),b=pt(k+1,i);
            const double direct=std::hypot(b[0]-a[0],b[1]-a[1],b[2]-a[2]);
            const double spare=s.spans[size_t(k)].restMm()-direct;
            if (!std::isfinite(spare))
                return fail(QString("第 %1 帧的夹具直距无效。").arg(i+1));
            if (spare<best) {best=spare;sample={k,b,direct};start=a;}
        }
        s.locations.push_back(start);
        s.spanFrames.push_back(sample);
        trace.frames[i].value=best;
        if (s.peak<0 || best<trace.frames[size_t(s.peak)].value) s.peak=int(i);
    }
    output=std::move(s);
    return true;
}

inline bool exportSpans(const QString& file,const Snapshot& now,const Snapshot* base,QString& error)
{
    error.clear();
    if (base) {
        difference(*base,now,error);
        if (!error.isEmpty()) return false;
    }
    TableWriter out(file,error);
    if (!out.start("方案,求解批次,线缆编号,线缆,检查范围,帧,时间(s),起点,终点,起点材料位置(mm),终点材料位置(mm),区段原长(mm),夹具直距(mm),余量(mm),本组最小,起点X(mm),起点Y(mm),起点Z(mm),终点X(mm),终点Y(mm),终点Z(mm),最大帧间隔(s),完整时段"))
        return false;
    const auto write=[&](const Snapshot& s,const QString& tag) {
        const auto& t=s.trace;
        if (!s.allowance() || s.peak<0 || size_t(s.peak)>=t.frames.size() ||
            t.frames.size()!=s.locations.size() || t.frames.size()!=s.spanFrames.size()) {
            error="区段数据不完整，无法导出。";
            return false;
        }
        for (size_t i=0;i<t.frames.size();++i) {
            const auto& rec=s.spanFrames[i];
            if (rec.index<0 || size_t(rec.index)>=s.spans.size()) {
                error="结果中的区段编号无效。";return false;
            }
            const auto& m=s.spans[size_t(rec.index)];
            QStringList row{tag,quoted(QString::fromStdString(t.run.runId)),QString::number(t.run.sourceId),
                quoted(s.object),quoted(s.title),QString::number(i+1),number(t.frames[i].seconds),
                LengthSpan::label(m.left),LengthSpan::label(m.right),number(m.fromMm),number(m.toMm),
                number(m.restMm()),number(rec.directMm),number(t.frames[i].value),int(i)==s.peak?"是":"否"};
            row << xyz(s.locations[i]) << xyz(rec.end) << number(s.maxSpacing) << (t.run.complete?"是":"否");
            if (!out.row(row)) return false;
        }
        return true;
    };
    return (!base || write(*base,"基准")) && write(now,"当前") && out.finish();
}
} // namespace MotionOcc::CableStudy
